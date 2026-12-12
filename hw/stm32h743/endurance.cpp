// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrumoy@gmail.com>

#include "board.hpp"

#include "ouroboros/spsc_queue.hpp"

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

using spsc_ring = ouroboros::spsc_inline<record, 16, ouroboros::atomic_concurrent, m7_layout>;

struct alignas(32) guarded
{
    std::uint8_t before[32];
    alignas(32) std::uint8_t bytes[64];
    std::uint8_t after[32];
};

__attribute__((section(".dma_axi"), aligned(32))) spsc_ring g_ring;
__attribute__((section(".dma_axi"), aligned(32))) guarded g_stage;

std::uint64_t g_accepted = 0;
volatile std::uint64_t g_delivered = 0;
volatile std::uint64_t g_unexpected = 0;
volatile std::uint32_t g_expect = 0;
volatile std::uint32_t g_fault = 0;

std::uint64_t g_rejected = 0;
std::uint64_t g_cancelled = 0;
std::uint64_t g_rollovers = 0;
std::uint64_t g_dma_pairs = 0;
std::uint32_t g_sequence = 0;
std::uint32_t g_since_service = 0;

constexpr std::uint64_t k_duration_cycles = 28800ULL * h743::k_cpu_hz;
constexpr std::uint64_t k_report_cycles = 60ULL * h743::k_cpu_hz;
constexpr char k_revision[] = "85745052e59507e981c2494f00286a1a6c533d49";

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

void uart_u64(std::uint64_t value)
{
    char digits[20];
    std::uint32_t count = 0;
    do
    {
        digits[count] = static_cast<char>('0' + static_cast<unsigned>(value % 10U));
        value /= 10U;
        ++count;
    } while (value != 0 && count < 20U);
    char text[21];
    std::uint32_t out = 0;
    while (count != 0)
    {
        --count;
        text[out] = digits[count];
        ++out;
    }
    text[out] = '\0';
    h743::uart_write(text);
}

void advance_sequence(std::uint32_t count)
{
    const std::uint32_t before = g_sequence;
    g_sequence += count;
    if (g_sequence < before)
    {
        ++g_rollovers;
    }
}

bool push_copy()
{
    const ouroboros::status code = g_ring.push(make_record(g_sequence));
    if (code == ouroboros::status::k_full)
    {
        ++g_rejected;
        return false;
    }
    if (code != ouroboros::status::k_ok)
    {
        g_fault = 1;
        return false;
    }
    advance_sequence(1);
    ++g_accepted;
    return true;
}

bool push_dma_pair()
{
    spsc_ring::write_reservation write;
    if (g_ring.reserve_write_contiguous(2, &write) != ouroboros::status::k_ok)
    {
        return push_copy();
    }
    auto* destination = write.spans().first.data;
    if ((reinterpret_cast<std::uintptr_t>(destination) & 31U) != 0 ||
        write.mark_external() != ouroboros::status::k_ok)
    {
        (void)write.cancel();
        return push_copy();
    }
    auto* staging = reinterpret_cast<record*>(g_stage.bytes);
    staging[0] = make_record(g_sequence);
    staging[1] = make_record(g_sequence + 1U);
    const ouroboros::cache_ops ops = h743::cache();
    const bool moved =
        ouroboros::invalidate_for_device_write(ouroboros::element_span<record>{destination, 2}, ops) ==
            ouroboros::status::k_ok &&
        ouroboros::clean_for_device_read(ouroboros::element_span<record>{staging, 2}, ops) ==
            ouroboros::status::k_ok &&
        h743::dma_m2m(staging, destination, sizeof(record) * 2U) && h743::dma_idle() &&
        ouroboros::invalidate_for_device_write(ouroboros::element_span<record>{destination, 2}, ops) ==
            ouroboros::status::k_ok &&
        valid_record(destination[0]) && destination[0].sequence == g_sequence &&
        destination[1].sequence == g_sequence + 1U;
    if (!moved || write.complete_after_quiesce(2) != ouroboros::status::k_ok)
    {
        g_fault = 2;
        return false;
    }
    advance_sequence(2);
    g_accepted += 2U;
    ++g_dma_pairs;
    return true;
}

void service_window()
{
    h743::delay_cycles(h743::k_cpu_hz / 10000U);
    spsc_ring::write_reservation write;
    if (g_ring.reserve_write(1, &write) != ouroboros::status::k_ok ||
        write.cancel() != ouroboros::status::k_ok)
    {
        g_fault = 3;
        return;
    }
    ++g_cancelled;
    const std::uint64_t before = g_dma_pairs;
    if (!push_dma_pair() || (g_dma_pairs == before && !push_dma_pair()) || g_dma_pairs == before)
    {
        g_fault = 2;
    }
}

[[nodiscard]] bool sentinels_ok()
{
    for (std::uint32_t index = 0; index < 32; ++index)
    {
        if (g_stage.before[index] != 0x5A || g_stage.after[index] != 0x5A)
        {
            return false;
        }
    }
    return true;
}

void paint()
{
    for (std::uint32_t index = 0; index < 32; ++index)
    {
        g_stage.before[index] = 0x5A;
        g_stage.after[index] = 0x5A;
    }
}

void report(const char* tag, std::uint64_t elapsed_s)
{
    h743::irq_mask_enter();
    const std::uint64_t accepted = g_accepted;
    const std::uint64_t delivered = g_delivered;
    const std::uint64_t unexpected = g_unexpected;
    const std::uint32_t fault = g_fault;
    h743::irq_mask_leave();
    h743::uart_write(tag);
    h743::uart_write(" s=");
    uart_u64(elapsed_s);
    h743::uart_write(" accepted=");
    uart_u64(accepted);
    h743::uart_write(" rejected=");
    uart_u64(g_rejected);
    h743::uart_write(" cancelled=");
    uart_u64(g_cancelled);
    h743::uart_write(" delivered=");
    uart_u64(delivered);
    h743::uart_write(" unexpected=");
    uart_u64(unexpected);
    h743::uart_write(" sentinel=");
    h743::uart_write(sentinels_ok() ? "0" : "1");
    h743::uart_write(" dma=");
    uart_u64(g_dma_pairs);
    h743::uart_write(" rollover=");
    uart_u64(g_rollovers);
    h743::uart_write(" fault=");
    h743::uart_u32(fault);
    h743::uart_write("\n");
}

} // namespace

extern "C" void tim6_dac_handler()
{
    *reinterpret_cast<volatile std::uint32_t*>(0x40001000 + 0x10) = 0;
    record out{};
    const ouroboros::status code = g_ring.pop(out);
    if (code == ouroboros::status::k_empty)
    {
        return;
    }
    if (code != ouroboros::status::k_ok || !valid_record(out) || out.sequence != g_expect)
    {
        g_unexpected = g_unexpected + 1U;
        g_fault = 4;
        return;
    }
    g_expect = g_expect + 1U;
    g_delivered = g_delivered + 1U;
}

extern "C" int main()
{
    h743::board_init();
    paint();
    h743::uart_write("ENDURANCE H743 lib=");
    h743::uart_write(k_revision);
    h743::uart_write("\n");
    h743::timer6_start(4);
    const std::uint64_t origin = h743::cycles64();
    std::uint64_t next_report = k_report_cycles;
    while (g_fault == 0 && h743::cycles64() - origin < k_duration_cycles)
    {
        const std::uint64_t elapsed = h743::cycles64() - origin;
        if (elapsed >= next_report)
        {
            if (!sentinels_ok())
            {
                g_fault = 5;
                break;
            }
            report("TICK", elapsed / h743::k_cpu_hz);
            next_report += k_report_cycles;
        }
        if (g_since_service >= 4096U)
        {
            service_window();
            g_since_service = 0;
        }
        else if (push_copy())
        {
            ++g_since_service;
        }
    }
    h743::timers_stop();
    record out{};
    while (g_fault == 0 && g_ring.pop(out) == ouroboros::status::k_ok)
    {
        if (!valid_record(out) || out.sequence != g_expect)
        {
            g_fault = 4;
            g_unexpected = g_unexpected + 1U;
            break;
        }
        g_expect = g_expect + 1U;
        g_delivered = g_delivered + 1U;
    }
    if (!sentinels_ok())
    {
        g_fault = 5;
    }
    const std::uint64_t elapsed_s = (h743::cycles64() - origin) / h743::k_cpu_hz;
    report(g_fault == 0 ? "FINAL" : "FAULT", elapsed_s);
    while (true)
    {
        __asm volatile("wfi");
    }
}
