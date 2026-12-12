// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrumoy@gmail.com>

#include "board.hpp"

#include "ouroboros/circular_history.hpp"
#include "ouroboros/mpsc_queue.hpp"
#include "ouroboros/spmc_queue.hpp"
#include "ouroboros/spsc_queue.hpp"
#include "ouroboros/sync_policy.hpp"

#include <cstdint>

namespace
{

using m7_layout = ouroboros::layout_policy<32, true>;

struct record
{
    std::uint32_t sequence;
    std::uint32_t checksum;
    std::uint32_t a;
    std::uint32_t b;
};

static_assert(sizeof(record) == 16, "DMA records are one half of a Cortex-M7 cache line");

using spsc_ring = ouroboros::spsc_inline<record, 16, ouroboros::atomic_concurrent, m7_layout>;
using mpsc_ring = ouroboros::mpsc_inline<record, 16, ouroboros::atomic_concurrent, m7_layout>;
using spmc_ring = ouroboros::spmc_inline<record, 16, ouroboros::atomic_concurrent, m7_layout>;
using history_ring = ouroboros::circular_history<record, 16>;

enum class irq_role : std::uint32_t
{
    idle = 0,
    spsc_produce,
    mpsc_produce,
    spmc_consume
};

struct alignas(32) guarded
{
    std::uint8_t before[32];
    alignas(32) std::uint8_t bytes[256];
    std::uint8_t after[32];
};

__attribute__((section(".dma_axi"), aligned(32))) spsc_ring g_spsc;
__attribute__((section(".dma_axi"), aligned(32))) mpsc_ring g_mpsc;
__attribute__((section(".dma_axi"), aligned(32))) spmc_ring g_spmc;
__attribute__((section(".dma_axi"), aligned(32))) guarded g_stage;
__attribute__((section(".dma_axi"), aligned(32))) guarded g_sink;
__attribute__((section(".dma_axi"))) history_ring g_history;

volatile irq_role g_role = irq_role::idle;
volatile std::uint32_t g_irq_accepted = 0;
volatile std::uint32_t g_irq_rejected = 0;
volatile std::uint32_t g_irq_delivered = 0;
volatile std::uint32_t g_seq_a = 0;
volatile std::uint32_t g_seq_b = 0;
volatile std::uint32_t g_in_tim6 = 0;
volatile std::uint32_t g_nested = 0;
volatile std::uint32_t g_masked_ticks = 0;
volatile std::uint32_t g_irq_cycles = 0;
volatile std::uint32_t g_irq_cycles_max = 0;

std::uint32_t g_pass = 0;
std::uint32_t g_fail = 0;

[[nodiscard]] record make_record(std::uint32_t sequence)
{
    record item{};
    item.sequence = sequence;
    item.checksum = sequence * 0x01000193U;
    item.a = sequence ^ 0xA5A5A5A5U;
    item.b = ~sequence;
    return item;
}

[[nodiscard]] bool valid_record(const record& item)
{
    return item.checksum == item.sequence * 0x01000193U && item.a == (item.sequence ^ 0xA5A5A5A5U) &&
           item.b == ~item.sequence;
}

void paint(guarded& block)
{
    for (std::uint8_t& byte : block.before)
    {
        byte = 0x5A;
    }
    for (std::uint8_t& byte : block.after)
    {
        byte = 0x5A;
    }
}

[[nodiscard]] bool sentinels_ok(const guarded& block)
{
    for (const std::uint8_t byte : block.before)
    {
        if (byte != 0x5A)
        {
            return false;
        }
    }
    for (const std::uint8_t byte : block.after)
    {
        if (byte != 0x5A)
        {
            return false;
        }
    }
    return true;
}

void report(const char* name, bool pass)
{
    h743::uart_write("CASE ");
    h743::uart_write(name);
    h743::uart_write(pass ? " PASS\n" : " FAIL\n");
    if (pass)
    {
        ++g_pass;
    }
    else
    {
        ++g_fail;
    }
}

void metric(const char* name, std::uint32_t value)
{
    h743::uart_write("METRIC ");
    h743::uart_write(name);
    h743::uart_write("=");
    h743::uart_u32(value);
    h743::uart_write("\n");
}

void sort_cycles(std::uint32_t* samples, std::uint32_t count)
{
    std::uint32_t gap = count / 2U;
    while (gap != 0)
    {
        for (std::uint32_t index = gap; index < count; ++index)
        {
            const std::uint32_t value = samples[index];
            std::uint32_t cursor = index;
            while (cursor >= gap && samples[cursor - gap] > value)
            {
                samples[cursor] = samples[cursor - gap];
                cursor -= gap;
            }
            samples[cursor] = value;
        }
        gap /= 2U;
    }
}

bool test_copy_order()
{
    std::uint32_t delivered = 0;
    std::uint32_t rejected = 0;
    bool ordered = true;
    for (std::uint32_t index = 0; index < 64; ++index)
    {
        const record item = make_record(index);
        const ouroboros::status pushed = g_spsc.push(item);
        if (pushed == ouroboros::status::k_full)
        {
            ++rejected;
        }
        else if (pushed != ouroboros::status::k_ok)
        {
            return false;
        }
        record out{};
        const ouroboros::status popped = g_spsc.pop(out);
        if (popped != ouroboros::status::k_ok || !valid_record(out) || out.sequence != index)
        {
            ordered = false;
        }
        else
        {
            ++delivered;
        }
    }
    metric("spsc_copy_delivered", delivered);
    metric("spsc_copy_rejected", rejected);
    return ordered && delivered == 64 && rejected == 0;
}

bool test_saturation()
{
    std::uint32_t accepted = 0;
    std::uint32_t rejected = 0;
    for (std::uint32_t index = 0; index < 24; ++index)
    {
        const ouroboros::status pushed = g_spsc.push(make_record(index));
        if (pushed == ouroboros::status::k_ok)
        {
            ++accepted;
        }
        else if (pushed == ouroboros::status::k_full)
        {
            ++rejected;
        }
        else
        {
            return false;
        }
    }
    std::uint32_t delivered = 0;
    bool ordered = true;
    for (std::uint32_t index = 0; index < accepted; ++index)
    {
        record out{};
        const ouroboros::status popped = g_spsc.pop(out);
        if (popped != ouroboros::status::k_ok || out.sequence != index)
        {
            ordered = false;
        }
        else
        {
            ++delivered;
        }
    }
    metric("spsc_sat_accepted", accepted);
    metric("spsc_sat_rejected", rejected);
    metric("spsc_sat_delivered", delivered);
    return ordered && accepted == 16 && rejected == 8 && delivered == accepted;
}

bool test_cancel_and_ownership()
{
    spsc_ring::write_reservation write;
    ouroboros::status code = g_spsc.reserve_write(4, &write);
    if (code != ouroboros::status::k_ok)
    {
        return false;
    }
    code = write.cancel();
    if (code != ouroboros::status::k_ok || g_spsc.writable_count() != 16)
    {
        return false;
    }

    code = g_spsc.reserve_write(4, &write);
    if (code != ouroboros::status::k_ok)
    {
        return false;
    }
    code = write.mark_external();
    if (code != ouroboros::status::k_ok)
    {
        return false;
    }
    code = write.cancel();
    if (code != ouroboros::status::k_device_owned)
    {
        return false;
    }
    if (!h743::dma_idle())
    {
        return false;
    }
    code = write.complete_after_quiesce(0);
    if (code != ouroboros::status::k_ok || g_spsc.readable_count() != 0)
    {
        return false;
    }

    code = g_spsc.reserve_write(2, &write);
    if (code != ouroboros::status::k_ok)
    {
        return false;
    }
    const auto spans = write.spans();
    if (spans.first.data == nullptr || spans.first.count != 2)
    {
        return false;
    }
    spans.first.data[0] = make_record(1);
    spans.first.data[1] = make_record(2);
    code = write.commit(1);
    if (code != ouroboros::status::k_ok)
    {
        return false;
    }
    code = write.cancel();
    if (code != ouroboros::status::k_ok)
    {
        return false;
    }
    record out{};
    if (g_spsc.pop(out) != ouroboros::status::k_ok || out.sequence != 1)
    {
        return false;
    }
    return g_spsc.pop(out) == ouroboros::status::k_empty;
}

void quiet_spsc()
{
    if (g_spsc.reset() == ouroboros::status::k_ok)
    {
        return;
    }
    (void)g_spsc.recover_producer(0);
    (void)g_spsc.recover_consumer(0);
    (void)g_spsc.reset();
}

bool dma_fail(std::uint32_t step)
{
    metric("dma_step", step);
    metric("dma_flags", h743::dma_flags());
    return false;
}

bool test_dma_zero_copy()
{
    quiet_spsc();
    paint(g_stage);
    paint(g_sink);
    const ouroboros::cache_ops ops = h743::cache();
    if ((reinterpret_cast<std::uintptr_t>(g_spsc.data()) & 31U) != 0)
    {
        return dma_fail(1);
    }
    spsc_ring::write_reservation write;
    ouroboros::status code = g_spsc.reserve_write_contiguous(2, &write);
    if (code != ouroboros::status::k_ok)
    {
        return dma_fail(2);
    }
    code = write.mark_external();
    if (code != ouroboros::status::k_ok)
    {
        return dma_fail(3);
    }
    const auto spans = write.spans();
    metric("dma_span", static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(spans.first.data)));
    if (ouroboros::invalidate_region_for_device_write(spans, ops) != ouroboros::status::k_ok)
    {
        return dma_fail(4);
    }
    auto* staging = reinterpret_cast<record*>(g_stage.bytes);
    staging[0] = make_record(7);
    staging[1] = make_record(8);
    if (ouroboros::clean_for_device_read(ouroboros::element_span<record>{staging, 2}, ops) !=
        ouroboros::status::k_ok)
    {
        return dma_fail(5);
    }
    const std::uint32_t dma_t0 = h743::cycles();
    if (!h743::dma_m2m(staging, spans.first.data, sizeof(record) * 2U))
    {
        return dma_fail(6);
    }
    metric("dma_m2m_cycles", h743::cycles() - dma_t0);
    if (!h743::dma_idle())
    {
        return dma_fail(7);
    }
    if (ouroboros::invalidate_region_for_device_write(spans, ops) != ouroboros::status::k_ok)
    {
        return dma_fail(8);
    }
    if (!valid_record(spans.first.data[0]) || spans.first.data[0].sequence != 7 ||
        spans.first.data[1].sequence != 8)
    {
        metric("dma_seq", spans.first.data[0].sequence);
        return dma_fail(9);
    }
    code = write.complete_after_quiesce(2);
    if (code != ouroboros::status::k_ok)
    {
        return dma_fail(10);
    }

    spsc_ring::read_reservation read;
    code = g_spsc.reserve_read_contiguous(2, &read);
    if (code != ouroboros::status::k_ok)
    {
        return dma_fail(11);
    }
    code = read.mark_external();
    if (code != ouroboros::status::k_ok || read.cancel() != ouroboros::status::k_device_owned)
    {
        return dma_fail(12);
    }
    const auto source = read.spans();
    if (ouroboros::clean_region_for_device_read(source, ops) != ouroboros::status::k_ok)
    {
        return dma_fail(13);
    }
    auto* sink = reinterpret_cast<record*>(g_sink.bytes);
    if (ouroboros::invalidate_for_device_write(ouroboros::element_span<record>{sink, 2}, ops) !=
        ouroboros::status::k_ok)
    {
        return dma_fail(14);
    }
    if (!h743::dma_m2m(source.first.data, sink, sizeof(record) * 2U))
    {
        return dma_fail(15);
    }
    if (ouroboros::invalidate_for_device_write(ouroboros::element_span<record>{sink, 2}, ops) !=
        ouroboros::status::k_ok)
    {
        return dma_fail(16);
    }
    if (!h743::dma_idle() || read.complete_after_quiesce(2) != ouroboros::status::k_ok)
    {
        return dma_fail(17);
    }
    char line[8];
    line[0] = 'D';
    line[1] = 'M';
    line[2] = 'A';
    line[3] = static_cast<char>('0' + static_cast<unsigned>(sink[0].sequence));
    line[4] = static_cast<char>('0' + static_cast<unsigned>(sink[1].sequence));
    line[5] = '\n';
    line[6] = '\0';
    const bool uart = h743::usart_dma_tx(line, 6);
    if (!uart || !valid_record(sink[0]) || sink[0].sequence != 7 || sink[1].sequence != 8 ||
        !sentinels_ok(g_stage) || !sentinels_ok(g_sink))
    {
        return dma_fail(18);
    }
    return true;
}

bool test_laps()
{
    quiet_spsc();
    std::uint32_t delivered = 0;
    for (std::uint32_t index = 0; index < 16U * 256U; ++index)
    {
        if (g_spsc.push(make_record(index)) != ouroboros::status::k_ok)
        {
            return false;
        }
        record out{};
        if (g_spsc.pop(out) != ouroboros::status::k_ok || out.sequence != index)
        {
            return false;
        }
        ++delivered;
    }
    metric("spsc_laps", delivered / 16U);
    return delivered == 16U * 256U;
}

bool test_history()
{
    for (std::uint32_t index = 0; index < 16; ++index)
    {
        if (g_history.write(make_record(index)) != ouroboros::status::k_ok)
        {
            return false;
        }
    }
    history_ring::snapshot pinned;
    if (g_history.pin(&pinned) != ouroboros::status::k_ok)
    {
        return false;
    }
    const ouroboros::status blocked = g_history.write(make_record(99));
    record copied[16]{};
    std::uint32_t count = 0;
    const ouroboros::status copied_status = g_history.copy_chronological(copied, 16, &count);
    pinned = history_ring::snapshot{};
    const ouroboros::status after = g_history.write(make_record(100));
    return blocked == ouroboros::status::k_device_owned && copied_status == ouroboros::status::k_ok &&
           count == 16 && copied[0].sequence == 0 && copied[15].sequence == 15 &&
           after == ouroboros::status::k_ok;
}

bool test_irq_mask()
{
    quiet_spsc();
    g_masked_ticks = 0;
    g_role = irq_role::spsc_produce;
    h743::timer6_start(999);
    h743::irq_mask_enter();
    h743::delay_cycles(h743::k_cpu_hz / 100U);
    const std::uint32_t during = g_masked_ticks;
    h743::irq_mask_leave();
    h743::delay_cycles(h743::k_cpu_hz / 50U);
    h743::timers_stop();
    g_role = irq_role::idle;
    const std::uint32_t after = g_masked_ticks;
    metric("irq_mask_during", during);
    metric("irq_mask_after", after);
    record out{};
    while (g_spsc.pop(out) == ouroboros::status::k_ok)
    {
    }
    return during == 0 && after > 0;
}

bool test_spsc_irq()
{
    quiet_spsc();
    g_irq_accepted = 0;
    g_irq_rejected = 0;
    g_irq_cycles = 0;
    g_irq_cycles_max = 0;
    g_seq_a = 0;
    g_role = irq_role::spsc_produce;
    h743::timer6_start(1999);
    const std::uint32_t start = h743::cycles();
    std::uint32_t delivered = 0;
    bool ordered = true;
    std::uint32_t expect = 0;
    while ((h743::cycles() - start) < h743::k_cpu_hz / 10U)
    {
        record out{};
        const ouroboros::status code = g_spsc.pop(out);
        if (code == ouroboros::status::k_empty)
        {
            continue;
        }
        if (code != ouroboros::status::k_ok || !valid_record(out) || out.sequence != expect)
        {
            ordered = false;
            break;
        }
        ++expect;
        ++delivered;
    }
    h743::timers_stop();
    g_role = irq_role::idle;
    record out{};
    while (g_spsc.pop(out) == ouroboros::status::k_ok)
    {
        if (!valid_record(out) || out.sequence != expect)
        {
            ordered = false;
        }
        ++expect;
        ++delivered;
    }
    metric("spsc_irq_accepted", g_irq_accepted);
    metric("spsc_irq_rejected", g_irq_rejected);
    metric("spsc_irq_delivered", delivered);
    metric("spsc_irq_cycles", g_irq_cycles);
    metric("spsc_irq_cycles_max", g_irq_cycles_max);
    return ordered && delivered == g_irq_accepted && delivered > 0;
}

bool test_mpsc_nested()
{
    g_irq_accepted = 0;
    g_irq_rejected = 0;
    g_seq_a = 0;
    g_seq_b = 0;
    g_nested = 0;
    g_role = irq_role::mpsc_produce;
    h743::timer6_start(499);
    h743::timer7_start(499);
    const std::uint32_t start = h743::cycles();
    std::uint32_t delivered = 0;
    bool intact = true;
    while ((h743::cycles() - start) < h743::k_cpu_hz / 20U)
    {
        record out{};
        const ouroboros::status code = g_mpsc.pop(out);
        if (code == ouroboros::status::k_empty || code == ouroboros::status::k_contention)
        {
            continue;
        }
        if (code != ouroboros::status::k_ok || !valid_record(out))
        {
            intact = false;
            break;
        }
        ++delivered;
    }
    h743::timers_stop();
    g_role = irq_role::idle;
    record out{};
    while (true)
    {
        const ouroboros::status code = g_mpsc.pop(out);
        if (code == ouroboros::status::k_empty)
        {
            break;
        }
        if (code != ouroboros::status::k_ok || !valid_record(out))
        {
            intact = false;
            break;
        }
        ++delivered;
    }
    metric("mpsc_accepted", g_irq_accepted);
    metric("mpsc_rejected", g_irq_rejected);
    metric("mpsc_delivered", delivered);
    metric("mpsc_nested", g_nested);
    return intact && delivered == g_irq_accepted && g_nested > 0;
}

bool test_spmc_preempt()
{
    g_irq_delivered = 0;
    g_role = irq_role::spmc_consume;
    std::uint32_t accepted = 0;
    for (std::uint32_t index = 0; index < 12; ++index)
    {
        if (g_spmc.push(make_record(index)) != ouroboros::status::k_ok)
        {
            return false;
        }
        ++accepted;
    }
    record primed{};
    std::uint32_t foreground = 0;
    bool intact = true;
    for (std::uint32_t index = 0; index < 4U; ++index)
    {
        if (g_spmc.pop(primed) != ouroboros::status::k_ok || !valid_record(primed))
        {
            intact = false;
            break;
        }
        ++foreground;
    }
    h743::timer6_start(199);
    h743::delay_cycles(h743::k_cpu_hz / 50U);
    h743::timers_stop();
    g_role = irq_role::idle;
    record out{};
    while (true)
    {
        const ouroboros::status code = g_spmc.pop(out);
        if (code == ouroboros::status::k_empty)
        {
            break;
        }
        if (code != ouroboros::status::k_ok || !valid_record(out))
        {
            intact = false;
            break;
        }
        ++foreground;
    }
    const std::uint32_t delivered = foreground + g_irq_delivered;
    metric("spmc_accepted", accepted);
    metric("spmc_delivered", delivered);
    metric("spmc_irq", g_irq_delivered);
    return intact && delivered == accepted && g_irq_delivered > 0 && foreground > 0;
}

void emit_perf(const char* name, std::uint32_t* samples, std::uint32_t count)
{
    sort_cycles(samples, count);
    h743::uart_write("PERF ");
    h743::uart_write(name);
    h743::uart_write(" min=");
    h743::uart_u32(samples[0]);
    h743::uart_write(" p50=");
    h743::uart_u32(samples[count / 2U]);
    h743::uart_write(" p99=");
    h743::uart_u32(samples[(count * 99U) / 100U]);
    h743::uart_write(" max=");
    h743::uart_u32(samples[count - 1U]);
    h743::uart_write("\n");
}

void test_performance()
{
    quiet_spsc();
    constexpr std::uint32_t k_samples = 256;
    std::uint32_t samples[k_samples];
    for (std::uint32_t index = 0; index < k_samples; ++index)
    {
        const record item = make_record(index);
        const std::uint32_t t0 = h743::cycles();
        const ouroboros::status pushed = g_spsc.push(item);
        record out{};
        const ouroboros::status popped = g_spsc.pop(out);
        const std::uint32_t dt = h743::cycles() - t0;
        samples[index] = (pushed == ouroboros::status::k_ok && popped == ouroboros::status::k_ok &&
                          out.sequence == index)
                             ? dt
                             : 0xFFFFFFFFU;
    }
    emit_perf("spsc_copy", samples, k_samples);

    for (std::uint32_t index = 0; index < k_samples; ++index)
    {
        const record item = make_record(index);
        const std::uint32_t t0 = h743::cycles();
        spsc_ring::write_reservation write;
        const ouroboros::status reserved = g_spsc.reserve_write(1, &write);
        if (reserved == ouroboros::status::k_ok)
        {
            write.spans().first.data[0] = item;
        }
        const ouroboros::status committed =
            reserved == ouroboros::status::k_ok ? write.commit(1) : reserved;
        spsc_ring::read_reservation read;
        const ouroboros::status acquired = g_spsc.reserve_read(1, &read);
        record out{};
        if (acquired == ouroboros::status::k_ok)
        {
            out = read.spans().first.data[0];
        }
        const ouroboros::status released =
            acquired == ouroboros::status::k_ok ? read.release(1) : acquired;
        const std::uint32_t dt = h743::cycles() - t0;
        samples[index] = (committed == ouroboros::status::k_ok &&
                          released == ouroboros::status::k_ok && out.sequence == index)
                             ? dt
                             : 0xFFFFFFFFU;
    }
    emit_perf("spsc_zero_copy", samples, k_samples);

    record slot{};
    for (std::uint32_t index = 0; index < k_samples; ++index)
    {
        const record item = make_record(index);
        const std::uint32_t t0 = h743::cycles();
        slot = item;
        const record out = slot;
        const std::uint32_t dt = h743::cycles() - t0;
        samples[index] = valid_record(out) ? dt : 0xFFFFFFFFU;
    }
    emit_perf("baseline_store", samples, k_samples);

    alignas(32) static std::uint8_t line[32];
    for (std::uint32_t index = 0; index < k_samples; ++index)
    {
        const std::uint32_t t0 = h743::cycles();
        h743::cache().clean(line, 32, nullptr);
        samples[index] = h743::cycles() - t0;
    }
    emit_perf("cache_clean_line", samples, k_samples);
    for (std::uint32_t index = 0; index < k_samples; ++index)
    {
        const std::uint32_t t0 = h743::cycles();
        h743::cache().invalidate(line, 32, nullptr);
        samples[index] = h743::cycles() - t0;
    }
    emit_perf("cache_invalidate_line", samples, k_samples);

    const std::uint32_t window = h743::k_cpu_hz / 20U;
    std::uint32_t copies = 0;
    std::uint32_t start = h743::cycles();
    while ((h743::cycles() - start) < window)
    {
        if (g_spsc.push(make_record(copies)) == ouroboros::status::k_ok)
        {
            record out{};
            if (g_spsc.pop(out) == ouroboros::status::k_ok)
            {
                ++copies;
            }
        }
    }
    metric("spsc_copy_pairs", copies);
    std::uint32_t zero_copies = 0;
    start = h743::cycles();
    while ((h743::cycles() - start) < window)
    {
        spsc_ring::write_reservation write;
        if (g_spsc.reserve_write(1, &write) != ouroboros::status::k_ok)
        {
            continue;
        }
        write.spans().first.data[0] = make_record(zero_copies);
        if (write.commit(1) != ouroboros::status::k_ok)
        {
            continue;
        }
        spsc_ring::read_reservation read;
        if (g_spsc.reserve_read(1, &read) != ouroboros::status::k_ok)
        {
            continue;
        }
        const record out = read.spans().first.data[0];
        if (read.release(1) == ouroboros::status::k_ok && valid_record(out))
        {
            ++zero_copies;
        }
    }
    metric("spsc_zero_copy_pairs", zero_copies);
    volatile std::uint32_t native_seq = 0;
    volatile std::uint32_t native_sum = 0;
    std::uint32_t native_pairs = 0;
    start = h743::cycles();
    while ((h743::cycles() - start) < window)
    {
        const record item = make_record(native_pairs);
        native_seq = item.sequence;
        native_sum = item.checksum;
        if (native_seq == native_pairs && native_sum == native_pairs * 0x01000193U)
        {
            ++native_pairs;
        }
    }
    metric("baseline_pairs", native_pairs);
}

[[nodiscard]] int run_cases()
{
    h743::uart_write("OURO H743 id=");
    h743::uart_u32(h743::chip_id());
    h743::uart_write(" cache_line=");
    h743::uart_u32(h743::cache_line_bytes());
    h743::uart_write("\n");
    h743::uart_write(
        "CASE spsc_two_producers SKIP reason=one_producer_one_consumer_only\n");
    h743::uart_write("CASE spmc_broadcast SKIP reason=work_distribution_not_broadcast\n");
    h743::uart_write("CASE irq_mask_multicore SKIP reason=single_core_mask_only\n");
    report("spsc_copy_order", test_copy_order());
    report("spsc_saturation", test_saturation());
    report("spsc_cancel_ownership", test_cancel_and_ownership());
    report("spsc_dma_cache", test_dma_zero_copy());
    report("spsc_index_laps", test_laps());
    report("history_pin", test_history());
    report("irq_mask", test_irq_mask());
    report("spsc_irq", test_spsc_irq());
    report("mpsc_nested", test_mpsc_nested());
    report("spmc_preempt", test_spmc_preempt());
    test_performance();
    metric("stack_used", h743::stack_used_bytes());
    metric("stack_size", h743::stack_size_bytes());
    metric("spsc_storage", static_cast<std::uint32_t>(spsc_ring::storage_bytes()));
    h743::uart_write("SUMMARY pass=");
    h743::uart_u32(g_pass);
    h743::uart_write(" fail=");
    h743::uart_u32(g_fail);
    h743::uart_write("\n");
    return g_fail == 0 ? 0 : 1;
}

} // namespace

extern "C" void tim6_dac_handler()
{
    const std::uint32_t entered = h743::cycles();
    *reinterpret_cast<volatile std::uint32_t*>(0x40001000 + 0x10) = 0;
    if (g_role == irq_role::idle)
    {
        return;
    }
    g_in_tim6 = 1;
    if (g_role == irq_role::spsc_produce)
    {
        const std::uint32_t before = g_seq_a;
        const record item = make_record(before);
        const ouroboros::status code = g_spsc.push(item);
        if (code == ouroboros::status::k_ok)
        {
            g_seq_a = before + 1U;
            g_irq_accepted = g_irq_accepted + 1U;
            g_masked_ticks = g_masked_ticks + 1U;
        }
        else
        {
            g_irq_rejected = g_irq_rejected + 1U;
        }
    }
    else if (g_role == irq_role::mpsc_produce)
    {
        const record item = make_record(g_seq_a | 0x01000000U);
        const ouroboros::status code = g_mpsc.push(item);
        if (code == ouroboros::status::k_ok)
        {
            g_seq_a = g_seq_a + 1U;
            g_irq_accepted = g_irq_accepted + 1U;
        }
        else
        {
            g_irq_rejected = g_irq_rejected + 1U;
        }
        *reinterpret_cast<volatile std::uint32_t*>(0xE000E204) = 1U << 23;
        std::uint32_t spins = 2000;
        while (g_nested == 0 && spins != 0)
        {
            --spins;
        }
    }
    else if (g_role == irq_role::spmc_consume)
    {
        record out{};
        const ouroboros::status code = g_spmc.pop(out);
        if (code == ouroboros::status::k_ok && valid_record(out))
        {
            g_irq_delivered = g_irq_delivered + 1U;
        }
    }
    g_in_tim6 = 0;
    const std::uint32_t spent = h743::cycles() - entered;
    g_irq_cycles = g_irq_cycles + spent;
    if (spent > g_irq_cycles_max)
    {
        g_irq_cycles_max = spent;
    }
}

extern "C" void tim7_handler()
{
    *reinterpret_cast<volatile std::uint32_t*>(0x40001400 + 0x10) = 0;
    if (g_in_tim6 != 0)
    {
        g_nested = g_nested + 1U;
    }
    if (g_role != irq_role::mpsc_produce)
    {
        return;
    }
    const record item = make_record(g_seq_b | 0x02000000U);
    const ouroboros::status code = g_mpsc.push(item);
    if (code == ouroboros::status::k_ok)
    {
        g_seq_b = g_seq_b + 1U;
        g_irq_accepted = g_irq_accepted + 1U;
    }
    else
    {
        g_irq_rejected = g_irq_rejected + 1U;
    }
}

extern "C" int main()
{
    h743::board_init();
    h743::led_toggle();
    const int result = run_cases();
    h743::led_toggle();
    while (true)
    {
        __asm volatile("wfi");
        if (result != 0)
        {
            h743::led_toggle();
        }
    }
}
