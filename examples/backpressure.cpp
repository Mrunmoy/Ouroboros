// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <iostream>

int main()
{
    ouroboros::spsc_inline<int, 2> ring;
    if (ring.push(1) != ouroboros::status::k_ok || ring.push(2) != ouroboros::status::k_ok)
    {
        return 1;
    }
    if (ring.push(3) != ouroboros::status::k_full)
    {
        return 1;
    }
    int value = 0;
    if (ring.pop(value) != ouroboros::status::k_ok || value != 1)
    {
        return 1;
    }
    if (ring.push(3) != ouroboros::status::k_ok)
    {
        return 1;
    }
    std::cout << "backpressure preserved 1\n";
    return 0;
}
