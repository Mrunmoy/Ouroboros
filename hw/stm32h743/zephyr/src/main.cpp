// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrumoy@gmail.com>

#include "ouroboros/circular_history.hpp"
#include "ouroboros/mpsc_queue.hpp"
#include "ouroboros/spmc_queue.hpp"
#include "ouroboros/spsc_queue.hpp"

#include <zephyr/kernel.h>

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
using mpsc_ring = ouroboros::mpsc_inline<record, 16, ouroboros::atomic_concurrent, m7_layout>;
using spmc_ring = ouroboros::spmc_inline<record, 16, ouroboros::atomic_concurrent, m7_layout>;
using history_ring = ouroboros::circular_history<record, 16>;

alignas(32) spsc_ring g_spsc;
alignas(32) mpsc_ring g_mpsc;
alignas(32) spmc_ring g_spmc;
history_ring g_history;
alignas(32) record g_dma_src[2];

std::uint32_t g_pass = 0;
std::uint32_t g_fail = 0;
volatile std::uint32_t g_spsc_ready = 0;
volatile std::uint32_t g_mpsc_ready = 0;
volatile std::uint32_t g_spmc_ready = 0;
volatile std::uint32_t g_spmc_a = 0;
volatile std::uint32_t g_spmc_b = 0;

K_THREAD_STACK_DEFINE(g_spsc_stack, 2048);
K_THREAD_STACK_DEFINE(g_mpsc_a_stack, 2048);
K_THREAD_STACK_DEFINE(g_mpsc_b_stack, 2048);
K_THREAD_STACK_DEFINE(g_spmc_a_stack, 2048);
K_THREAD_STACK_DEFINE(g_spmc_b_stack, 2048);
k_thread g_spsc_thread;
k_thread g_mpsc_a_thread;
k_thread g_mpsc_b_thread;
k_thread g_spmc_a_thread;
k_thread g_spmc_b_thread;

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

void report(const char* name, bool passed)
{
    printk("CASE %s %s\n", name, passed ? "PASS" : "FAIL");
    if (passed)
    {
        ++g_pass;
    }
    else
    {
        ++g_fail;
    }
}

void reg_write(std::uint32_t address, std::uint32_t value)
{
    *reinterpret_cast<volatile std::uint32_t*>(address) = value;
}

[[nodiscard]] std::uint32_t reg_read(std::uint32_t address)
{
    return *reinterpret_cast<volatile std::uint32_t*>(address);
}

void cache_clean(void* address, std::size_t length, void*)
{
    auto cursor = reinterpret_cast<std::uintptr_t>(address);
    const auto end = cursor + length;
    while (cursor < end)
    {
        reg_write(0xE000EF68, static_cast<std::uint32_t>(cursor));
        cursor += 32U;
    }
    __asm volatile("dsb" ::: "memory");
    __asm volatile("isb" ::: "memory");
}

void cache_invalidate(void* address, std::size_t length, void*)
{
    auto cursor = reinterpret_cast<std::uintptr_t>(address);
    const auto end = cursor + length;
    while (cursor < end)
    {
        reg_write(0xE000EF5C, static_cast<std::uint32_t>(cursor));
        cursor += 32U;
    }
    __asm volatile("dsb" ::: "memory");
    __asm volatile("isb" ::: "memory");
}

[[nodiscard]] ouroboros::cache_ops cache()
{
    ouroboros::cache_ops ops{};
    ops.clean = &cache_clean;
    ops.invalidate = &cache_invalidate;
    ops.line_bytes = 32;
    return ops;
}

[[nodiscard]] bool dma_m2m(const void* source, void* destination, std::uint32_t bytes)
{
    constexpr std::uint32_t dma = 0x40020000;
    reg_write(0x580244D8, reg_read(0x580244D8) | 1U);
    const std::uint32_t base = dma + 0x10U;
    reg_write(base, reg_read(base) & ~1U);
    reg_write(dma + 0x08, (1U << 0) | (1U << 2) | (1U << 3) | (1U << 4) | (1U << 5));
    reg_write(base + 0x14, (1U << 2) | 3U);
    reg_write(base + 0x04, bytes / 4U);
    reg_write(base + 0x08, reinterpret_cast<std::uint32_t>(source));
    reg_write(base + 0x0C, reinterpret_cast<std::uint32_t>(destination));
    __asm volatile("dmb" ::: "memory");
    reg_write(base, (2U << 6) | (1U << 9) | (1U << 10) | (2U << 11) | (2U << 13) | (1U << 16) | 1U);
    for (std::uint32_t spins = 0; spins < 2000000U; ++spins)
    {
        const std::uint32_t flags = reg_read(dma);
        if ((flags & (1U << 3)) != 0)
        {
            return false;
        }
        if ((flags & (1U << 5)) != 0 && (reg_read(base) & 1U) == 0)
        {
            return true;
        }
    }
    return false;
}

void spsc_producer(void*, void*, void*)
{
    while (g_spsc_ready == 0)
    {
        k_msleep(1);
    }
    for (std::uint32_t index = 0; index < 48; ++index)
    {
        while (g_spsc.push(make_record(index)) != ouroboros::status::k_ok)
        {
            k_msleep(1);
        }
        k_msleep(1);
    }
}

void mpsc_producer_a(void*, void*, void*)
{
    while (g_mpsc_ready == 0)
    {
        k_msleep(1);
    }
    for (std::uint32_t index = 0; index < 16; ++index)
    {
        while (g_mpsc.push(make_record(index | 0x01000000U)) != ouroboros::status::k_ok)
        {
            k_msleep(1);
        }
        k_msleep(1);
    }
}

void mpsc_producer_b(void*, void*, void*)
{
    while (g_mpsc_ready == 0)
    {
        k_msleep(1);
    }
    for (std::uint32_t index = 0; index < 16; ++index)
    {
        while (g_mpsc.push(make_record(index | 0x02000000U)) != ouroboros::status::k_ok)
        {
            k_msleep(1);
        }
        k_msleep(1);
    }
}

void spmc_consumer_a(void*, void*, void*)
{
    while (g_spmc_ready == 0)
    {
        k_msleep(1);
    }
    while (g_spmc_a < 12U)
    {
        record out{};
        if (g_spmc.pop(out) == ouroboros::status::k_ok && valid_record(out))
        {
            g_spmc_a = g_spmc_a + 1U;
        }
        k_msleep(1);
    }
}

void spmc_consumer_b(void*, void*, void*)
{
    while (g_spmc_ready == 0)
    {
        k_msleep(1);
    }
    while (g_spmc_b < 12U)
    {
        record out{};
        if (g_spmc.pop(out) == ouroboros::status::k_ok && valid_record(out))
        {
            g_spmc_b = g_spmc_b + 1U;
        }
        k_msleep(1);
    }
}

bool test_saturation()
{
    std::uint32_t accepted = 0;
    std::uint32_t rejected = 0;
    for (std::uint32_t index = 0; index < 24; ++index)
    {
        const ouroboros::status code = g_spsc.push(make_record(index));
        if (code == ouroboros::status::k_ok)
        {
            ++accepted;
        }
        else if (code == ouroboros::status::k_full)
        {
            ++rejected;
        }
        else
        {
            return false;
        }
    }
    std::uint32_t delivered = 0;
    record out{};
    while (g_spsc.pop(out) == ouroboros::status::k_ok)
    {
        if (!valid_record(out) || out.sequence != delivered)
        {
            return false;
        }
        ++delivered;
    }
    return accepted == 16 && rejected == 8 && delivered == 16;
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
    pinned = history_ring::snapshot{};
    return blocked == ouroboros::status::k_device_owned &&
           g_history.write(make_record(100)) == ouroboros::status::k_ok;
}

bool test_dma()
{
    (void)g_spsc.reset();
    spsc_ring::write_reservation write;
    if (g_spsc.reserve_write_contiguous(2, &write) != ouroboros::status::k_ok ||
        write.mark_external() != ouroboros::status::k_ok)
    {
        return false;
    }
    g_dma_src[0] = make_record(7);
    g_dma_src[1] = make_record(8);
    const ouroboros::cache_ops ops = cache();
    auto* destination = write.spans().first.data;
    if (ouroboros::invalidate_for_device_write(ouroboros::element_span<record>{destination, 2}, ops) !=
            ouroboros::status::k_ok ||
        ouroboros::clean_for_device_read(ouroboros::element_span<record>{g_dma_src, 2}, ops) !=
            ouroboros::status::k_ok ||
        !dma_m2m(g_dma_src, destination, sizeof(record) * 2U))
    {
        return false;
    }
    if (ouroboros::invalidate_for_device_write(ouroboros::element_span<record>{destination, 2}, ops) !=
        ouroboros::status::k_ok)
    {
        return false;
    }
    const bool intact = valid_record(destination[0]) && destination[0].sequence == 7 &&
                        destination[1].sequence == 8;
    return intact && write.complete_after_quiesce(2) == ouroboros::status::k_ok;
}

} // namespace

int main()
{
    printk("ZEPHYR H743\n");
    report("zephyr_saturation", test_saturation());
    report("zephyr_history", test_history());

    k_thread_create(&g_spsc_thread, g_spsc_stack, K_THREAD_STACK_SIZEOF(g_spsc_stack), spsc_producer,
                    nullptr, nullptr, nullptr, 6, 0, K_NO_WAIT);
    k_thread_create(&g_mpsc_a_thread, g_mpsc_a_stack, K_THREAD_STACK_SIZEOF(g_mpsc_a_stack),
                    mpsc_producer_a, nullptr, nullptr, nullptr, 6, 0, K_NO_WAIT);
    k_thread_create(&g_mpsc_b_thread, g_mpsc_b_stack, K_THREAD_STACK_SIZEOF(g_mpsc_b_stack),
                    mpsc_producer_b, nullptr, nullptr, nullptr, 6, 0, K_NO_WAIT);
    k_thread_create(&g_spmc_a_thread, g_spmc_a_stack, K_THREAD_STACK_SIZEOF(g_spmc_a_stack),
                    spmc_consumer_a, nullptr, nullptr, nullptr, 6, 0, K_NO_WAIT);
    k_thread_create(&g_spmc_b_thread, g_spmc_b_stack, K_THREAD_STACK_SIZEOF(g_spmc_b_stack),
                    spmc_consumer_b, nullptr, nullptr, nullptr, 6, 0, K_NO_WAIT);

    (void)g_spsc.reset();
    g_spsc_ready = 1;
    std::uint32_t expect = 0;
    bool spsc_ok = true;
    while (expect < 48U)
    {
        record out{};
        const ouroboros::status code = g_spsc.pop(out);
        if (code == ouroboros::status::k_empty)
        {
            k_msleep(1);
            continue;
        }
        if (code != ouroboros::status::k_ok || !valid_record(out) || out.sequence != expect)
        {
            spsc_ok = false;
            break;
        }
        ++expect;
    }
    report("zephyr_spsc", spsc_ok && expect == 48U);

    g_mpsc_ready = 1;
    std::uint32_t got_a = 0;
    std::uint32_t got_b = 0;
    std::uint32_t got = 0;
    bool mpsc_ok = true;
    while (got < 32U)
    {
        record out{};
        const ouroboros::status code = g_mpsc.pop(out);
        if (code == ouroboros::status::k_empty || code == ouroboros::status::k_contention)
        {
            k_msleep(1);
            continue;
        }
        if (code != ouroboros::status::k_ok || !valid_record(out))
        {
            mpsc_ok = false;
            break;
        }
        const std::uint32_t tag = out.sequence & 0xFF000000U;
        if (tag == 0x01000000U)
        {
            ++got_a;
        }
        else if (tag == 0x02000000U)
        {
            ++got_b;
        }
        else
        {
            mpsc_ok = false;
            break;
        }
        ++got;
    }
    report("zephyr_mpsc", mpsc_ok && got_a == 16U && got_b == 16U);

    g_spmc_ready = 1;
    std::uint32_t pushed = 0;
    bool spmc_intact = true;
    while (pushed < 24U)
    {
        const ouroboros::status code = g_spmc.push(make_record(pushed));
        if (code == ouroboros::status::k_ok)
        {
            ++pushed;
        }
        else if (code != ouroboros::status::k_full && code != ouroboros::status::k_contention)
        {
            spmc_intact = false;
            break;
        }
        k_msleep(1);
    }
    std::uint32_t spins = 0;
    while (g_spmc_a + g_spmc_b < 24U && spins < 5000U)
    {
        k_msleep(1);
        ++spins;
    }
    report("zephyr_spmc", spmc_intact && g_spmc_a == 12U && g_spmc_b == 12U && pushed == 24U);
    report("zephyr_dma", test_dma());
    printk("SUMMARY pass=%u fail=%u\n", g_pass, g_fail);
    return 0;
}
