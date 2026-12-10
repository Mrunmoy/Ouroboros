// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/mpsc_queue.hpp"

#include <iostream>

int main()
{
    ouroboros::mpsc_inline<int, 8> ring;
    if (ring.push(7) != ouroboros::status::k_ok)
    {
        return 1;
    }
    int value = 0;
    if (ring.pop(value) != ouroboros::status::k_ok || value != 7)
    {
        return 1;
    }
    std::cout << "basic_mpsc 7\n";
    return 0;
}
