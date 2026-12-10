// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

extern "C"
{
#include "posix_board_if.h"
}

namespace
{

ouroboros::spsc_inline<int, 32> g_ring;
constexpr int k_count = 100;

void producer(void*, void*, void*)
{
    for (int value = 0; value < k_count; ++value)
    {
        while (g_ring.push(value) != ouroboros::status::k_ok)
        {
            k_yield();
        }
    }
}

K_THREAD_STACK_DEFINE(g_stack, 2048);
k_thread g_thread;

} // namespace

int main()
{
    k_thread_create(&g_thread, g_stack, K_THREAD_STACK_SIZEOF(g_stack), producer, nullptr, nullptr,
                    nullptr, K_PRIO_PREEMPT(0), 0, K_NO_WAIT);
    for (int expect = 0; expect < k_count; ++expect)
    {
        int value = -1;
        while (g_ring.pop(value) != ouroboros::status::k_ok)
        {
            k_yield();
        }
        if (value != expect)
        {
            printk("ouroboros zephyr mismatch %d\n", value);
            return 1;
        }
    }
    k_thread_join(&g_thread, K_FOREVER);
    printk("ouroboros zephyr ok %d\n", k_count);
    posix_exit(0);
}
