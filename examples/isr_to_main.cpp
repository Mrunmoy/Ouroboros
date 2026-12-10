// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <iostream>

// Host stand-in for a single-core interrupt mask. No interrupt fires here.
int g_depth = 0;

void mask_enter()
{
    ++g_depth;
}

void mask_leave()
{
    --g_depth;
}

int main()
{
    using policy = ouroboros::irq_mask<mask_enter, mask_leave>;
    ouroboros::spsc_inline<int, 8, policy, ouroboros::compact_layout> ring;
    if (ring.k_multicore)
    {
        return 1;
    }
    if (ring.push(4) != ouroboros::status::k_ok)
    {
        return 1;
    }
    int value = 0;
    if (ring.pop(value) != ouroboros::status::k_ok || value != 4 || g_depth != 0)
    {
        return 1;
    }
    std::cout << "isr_to_main host-simulation 4\n";
    return 0;
}
