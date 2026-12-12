// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrumoy@gmail.com>

#include "board.hpp"

#include "ouroboros/circular_history.hpp"
#include "ouroboros/mpsc_queue.hpp"
#include "ouroboros/spmc_queue.hpp"
#include "ouroboros/spsc_queue.hpp"

#include "FreeRTOS.h"
#include "task.h"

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
volatile std::uint32_t g_spsc_pushed = 0;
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

void spsc_producer(void* /* argument */)
{
    while (g_spsc_ready == 0)
    {
        vTaskDelay(1);
    }
    for (std::uint32_t index = 0; index < 48; ++index)
    {
        while (g_spsc.push(make_record(index)) != ouroboros::status::k_ok)
        {
            vTaskDelay(1);
        }
        g_spsc_pushed = index + 1U;
        vTaskDelay(1);
    }
    vTaskSuspend(nullptr);
}

void mpsc_producer_a(void* /* argument */)
{
    while (g_mpsc_ready == 0)
    {
        vTaskDelay(1);
    }
    for (std::uint32_t index = 0; index < 16; ++index)
    {
        while (g_mpsc.push(make_record(index | 0x01000000U)) != ouroboros::status::k_ok)
        {
            vTaskDelay(1);
        }
        g_mpsc_a = g_mpsc_a + 1U;
        vTaskDelay(1);
    }
    vTaskSuspend(nullptr);
}

void mpsc_producer_b(void* /* argument */)
{
    while (g_mpsc_ready == 0)
    {
        vTaskDelay(1);
    }
    for (std::uint32_t index = 0; index < 16; ++index)
    {
        while (g_mpsc.push(make_record(index | 0x02000000U)) != ouroboros::status::k_ok)
        {
            vTaskDelay(1);
        }
        g_mpsc_b = g_mpsc_b + 1U;
        vTaskDelay(1);
    }
    vTaskSuspend(nullptr);
}

void spmc_consumer_a(void* /* argument */)
{
    while (g_spmc_ready == 0)
    {
        vTaskDelay(1);
    }
    while (g_spmc_a < 12U)
    {
        record out{};
        if (g_spmc.pop(out) == ouroboros::status::k_ok && valid_record(out))
        {
            g_spmc_a = g_spmc_a + 1U;
        }
        vTaskDelay(1);
    }
    vTaskSuspend(nullptr);
}

void spmc_consumer_b(void* /* argument */)
{
    while (g_spmc_ready == 0)
    {
        vTaskDelay(1);
    }
    while (g_spmc_b < 12U)
    {
        record out{};
        if (g_spmc.pop(out) == ouroboros::status::k_ok && valid_record(out))
        {
            g_spmc_b = g_spmc_b + 1U;
        }
        vTaskDelay(1);
    }
    vTaskSuspend(nullptr);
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

void runner(void* /* argument */)
{
    h743::uart_write("task\n");
    report("freertos_saturation", test_saturation());
    report("freertos_history", test_history());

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
            vTaskDelay(1);
            continue;
        }
        if (code != ouroboros::status::k_ok || !valid_record(out) || out.sequence != expect)
        {
            spsc_ok = false;
            break;
        }
        ++expect;
    }
    report("freertos_spsc", spsc_ok && expect == 48U);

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
            vTaskDelay(1);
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
    report("freertos_mpsc", mpsc_ok && got_a == 16U && got_b == 16U);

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
        vTaskDelay(1);
    }
    std::uint32_t spins = 0;
    while (g_spmc_a + g_spmc_b < 24U && spins < 5000U)
    {
        vTaskDelay(1);
        ++spins;
    }
    report("freertos_spmc",
           spmc_intact && g_spmc_a == 12U && g_spmc_b == 12U && pushed == 24U);
    report("freertos_dma", test_dma());

    h743::uart_write("SUMMARY pass=");
    h743::uart_u32(g_pass);
    h743::uart_write(" fail=");
    h743::uart_u32(g_fail);
    h743::uart_write("\n");
    vTaskSuspend(nullptr);
}

StaticTask_t g_runner_tcb;
StaticTask_t g_spsc_tcb;
StaticTask_t g_mpsc_a_tcb;
StaticTask_t g_mpsc_b_tcb;
StaticTask_t g_spmc_a_tcb;
StaticTask_t g_spmc_b_tcb;
StackType_t g_runner_stack[384];
StackType_t g_spsc_stack[256];
StackType_t g_mpsc_a_stack[256];
StackType_t g_mpsc_b_stack[256];
StackType_t g_spmc_a_stack[256];
StackType_t g_spmc_b_stack[256];

extern "C" int main()
{
    h743::board_init();
    h743::uart_write("FREERTOS H743\n");
    (void)xTaskCreateStatic(runner, "runner", 384, nullptr, 3, g_runner_stack, &g_runner_tcb);
    (void)xTaskCreateStatic(spsc_producer, "spsc", 256, nullptr, 2, g_spsc_stack, &g_spsc_tcb);
    (void)xTaskCreateStatic(mpsc_producer_a, "mpsc_a", 256, nullptr, 2, g_mpsc_a_stack,
                            &g_mpsc_a_tcb);
    (void)xTaskCreateStatic(mpsc_producer_b, "mpsc_b", 256, nullptr, 2, g_mpsc_b_stack,
                            &g_mpsc_b_tcb);
    (void)xTaskCreateStatic(spmc_consumer_a, "spmc_a", 256, nullptr, 2, g_spmc_a_stack,
                            &g_spmc_a_tcb);
    (void)xTaskCreateStatic(spmc_consumer_b, "spmc_b", 256, nullptr, 2, g_spmc_b_stack,
                            &g_spmc_b_tcb);
    vTaskStartScheduler();
    h743::uart_write("scheduler returned\n");
    while (true)
    {
    }
}

} // namespace

extern "C" void vApplicationGetIdleTaskMemory(StaticTask_t** tcb,
                                              StackType_t** stack,
                                              std::uint32_t* depth)
{
    static StaticTask_t idle_tcb;
    static StackType_t idle_stack[256];
    *tcb = &idle_tcb;
    *stack = idle_stack;
    *depth = 256;
}
