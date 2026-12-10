// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <iostream>

int main()
{
    ouroboros::spsc_inline<int, 8, ouroboros::single_context, ouroboros::compact_layout> ring;
    for (int cycle = 0; cycle < 5; ++cycle)
    {
        if (ring.push(cycle) != ouroboros::status::k_ok)
        {
            return 1;
        }
        int value = -1;
        if (ring.pop(value) != ouroboros::status::k_ok || value != cycle)
        {
            return 1;
        }
    }
    std::cout << "superloop 5\n";
    return 0;
}
