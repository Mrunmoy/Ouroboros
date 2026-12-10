// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spmc_queue.hpp"

#include <iostream>

// One consumer receives each element. This is work distribution, not broadcast.
int main()
{
    ouroboros::spmc_inline<int, 8> ring;
    if (ring.push(9) != ouroboros::status::k_ok)
    {
        return 1;
    }
    int value = 0;
    if (ring.pop(value) != ouroboros::status::k_ok || value != 9)
    {
        return 1;
    }
    if (ring.pop(value) != ouroboros::status::k_empty)
    {
        return 1;
    }
    std::cout << "basic_spmc 9\n";
    return 0;
}
