// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <iostream>

// Host simulation of a ThreadX critical section. The RTOS kernel is not started
// and this binary is not evidence of on-target execution.
void tx_interrupt_control_enter() {}
void tx_interrupt_control_leave() {}

int main()
{
    using policy = ouroboros::irq_mask<tx_interrupt_control_enter, tx_interrupt_control_leave>;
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
    std::cout << "threadx_queue.cpp host-simulation\n";
    return 0;
}
