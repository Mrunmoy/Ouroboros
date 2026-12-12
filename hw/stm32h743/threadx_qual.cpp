// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrumoy@gmail.com>

#include "board.hpp"

#include "ouroboros/circular_history.hpp"
#include "ouroboros/mpsc_queue.hpp"
#include "ouroboros/spmc_queue.hpp"
#include "ouroboros/spsc_queue.hpp"

#include "tx_api.h"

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

__attribute__((section(".dma_axi"), aligned(32))) spsc_ring g_spsc;
__attribute__((section(".dma_axi"), aligned(32))) mpsc_ring g_mpsc;
__attribute__((section(".dma_axi"), aligned(32))) spmc_ring g_spmc;
__attribute__((section(".dma_axi"), aligned(32))) history_ring g_history;
__attribute__((section(".dma_axi"), aligned(32))) record g_dma_src[2];

std::uint32_t g_pass = 0;
std::uint32_t g_fail = 0;
volatile std::uint32_t g_spsc_ready = 0;
volatile std::uint32_t g_mpsc_ready = 0;
volatile std::uint32_t g_spmc_ready = 0;
volatile std::uint32_t g_mpsc_a = 0;
volatile std::uint32_t g_mpsc_b = 0;
volatile std::uint32_t g_spmc_a = 0;
volatile std::uint32_t g_spmc_b = 0;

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
    h743::uart_write("CASE ");
    h743::uart_write(name);
    h743::uart_write(passed ? " PASS\n" : " FAIL\n");
    if (passed)
    {
        ++g_pass;
    }
    else
    {
        ++g_fail;
    }
}

void pause()
{
    tx_thread_sleep(1);
}

void spsc_producer(ULONG /* argument */)
{
    while (g_spsc_ready == 0)
    {
        pause();
    }
    for (std::uint32_t index = 0; index < 48; ++index)
    {
        while (g_spsc.push(make_record(index)) != ouroboros::status::k_ok)
        {
            pause();
        }
        pause();
    }
    tx_thread_suspend(tx_thread_identify());
}

void mpsc_producer_a(ULONG /* argument */)
{
    while (g_mpsc_ready == 0)
    {
        pause();
    }
    for (std::uint32_t index = 0; index < 16; ++index)
    {
        while (g_mpsc.push(make_record(index | 0x01000000U)) != ouroboros::status::k_ok)
        {
            pause();
        }
        g_mpsc_a = g_mpsc_a + 1U;
        pause();
    }
    tx_thread_suspend(tx_thread_identify());
}

void mpsc_producer_b(ULONG /* argument */)
{
    while (g_mpsc_ready == 0)
    {
        pause();
    }
    for (std::uint32_t index = 0; index < 16; ++index)
    {
        while (g_mpsc.push(make_record(index | 0x02000000U)) != ouroboros::status::k_ok)
        {
            pause();
        }
        g_mpsc_b = g_mpsc_b + 1U;
        pause();
    }
    tx_thread_suspend(tx_thread_identify());
}

void spmc_consumer_a(ULONG /* argument */)
{
    while (g_spmc_ready == 0)
    {
        pause();
    }
    while (g_spmc_a < 12U)
    {
        record out{};
        if (g_spmc.pop(out) == ouroboros::status::k_ok && valid_record(out))
        {
            g_spmc_a = g_spmc_a + 1U;
        }
        pause();
    }
    tx_thread_suspend(tx_thread_identify());
}

void spmc_consumer_b(ULONG /* argument */)
{
    while (g_spmc_ready == 0)
    {
        pause();
    }
    while (g_spmc_b < 12U)
    {
        record out{};
        if (g_spmc.pop(out) == ouroboros::status::k_ok && valid_record(out))
        {
            g_spmc_b = g_spmc_b + 1U;
        }
        pause();
    }
    tx_thread_suspend(tx_thread_identify());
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
    const ouroboros::cache_ops ops = h743::cache();
    auto* destination = write.spans().first.data;
    if (ouroboros::invalidate_for_device_write(ouroboros::element_span<record>{destination, 2}, ops) !=
            ouroboros::status::k_ok ||
        ouroboros::clean_for_device_read(ouroboros::element_span<record>{g_dma_src, 2}, ops) !=
            ouroboros::status::k_ok ||
        !h743::dma_m2m(g_dma_src, destination, sizeof(record) * 2U) || !h743::dma_idle())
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

void runner(ULONG /* argument */)
{
    h743::uart_write("task\n");
    report("threadx_saturation", test_saturation());
    report("threadx_history", test_history());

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
            pause();
            continue;
        }
        if (code != ouroboros::status::k_ok || !valid_record(out) || out.sequence != expect)
        {
            spsc_ok = false;
            break;
        }
        ++expect;
    }
    report("threadx_spsc", spsc_ok && expect == 48U);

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
            pause();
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
    report("threadx_mpsc", mpsc_ok && got_a == 16U && got_b == 16U);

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
        pause();
    }
    std::uint32_t spins = 0;
    while (g_spmc_a + g_spmc_b < 24U && spins < 5000U)
    {
        pause();
        ++spins;
    }
    report("threadx_spmc", spmc_intact && g_spmc_a == 12U && g_spmc_b == 12U && pushed == 24U);
    report("threadx_dma", test_dma());

    h743::uart_write("SUMMARY pass=");
    h743::uart_u32(g_pass);
    h743::uart_write(" fail=");
    h743::uart_u32(g_fail);
    h743::uart_write("\n");
    tx_thread_suspend(tx_thread_identify());
}

TX_THREAD g_runner;
TX_THREAD g_spsc_thread;
TX_THREAD g_mpsc_a_thread;
TX_THREAD g_mpsc_b_thread;
TX_THREAD g_spmc_a_thread;
TX_THREAD g_spmc_b_thread;
ULONG g_runner_stack[384];
ULONG g_spsc_stack[256];
ULONG g_mpsc_a_stack[256];
ULONG g_mpsc_b_stack[256];
ULONG g_spmc_a_stack[256];
ULONG g_spmc_b_stack[256];

void create(TX_THREAD* thread, char* name, void (*entry)(ULONG), ULONG* stack, ULONG words, UINT priority)
{
    (void)tx_thread_create(thread, name, entry, 0, stack, words * sizeof(ULONG), priority, priority,
                           TX_NO_TIME_SLICE, TX_AUTO_START);
}

} // namespace

extern "C" void tx_application_define(void* /* first_unused */)
{
    create(&g_runner, const_cast<char*>("runner"), runner, g_runner_stack, 384, 1);
    create(&g_spsc_thread, const_cast<char*>("spsc"), spsc_producer, g_spsc_stack, 256, 2);
    create(&g_mpsc_a_thread, const_cast<char*>("mpsc_a"), mpsc_producer_a, g_mpsc_a_stack, 256, 2);
    create(&g_mpsc_b_thread, const_cast<char*>("mpsc_b"), mpsc_producer_b, g_mpsc_b_stack, 256, 2);
    create(&g_spmc_a_thread, const_cast<char*>("spmc_a"), spmc_consumer_a, g_spmc_a_stack, 256, 2);
    create(&g_spmc_b_thread, const_cast<char*>("spmc_b"), spmc_consumer_b, g_spmc_b_stack, 256, 2);
}

extern "C" int main()
{
    h743::board_init();
    h743::uart_write("THREADX H743\n");
    tx_kernel_enter();
    while (true)
    {
    }
}
