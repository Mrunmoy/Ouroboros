// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <iostream>

// Host simulation of a Zephyr critical section. The RTOS kernel is not started
// and this binary is not evidence of on-target execution.
void k_sched_lock() {}
void k_sched_unlock() {}

int main()
{
    using policy = ouroboros::irq_mask<k_sched_lock, k_sched_unlock>;
    ouroboros::spsc_inline<int, 8, policy, ouroboros::compact_layout> ring;
    if (ring.k_multicore || !ring.k_irq_safe)
    {
        return 1;
    }
    if (ring.push(1) != ouroboros::status::k_ok)
    {
        return 1;
    }
    int value = 0;
    if (ring.pop(value) != ouroboros::status::k_ok || value != 1)
    {
        return 1;
    }
    std::cout << "zephyr_queue.cpp host-simulation\n";
    return 0;
}
