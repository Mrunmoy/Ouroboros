// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <iostream>

int main()
{
    ouroboros::spsc_inline<int, 16> ring;
    const int input[] = {10, 20, 30, 40};
    if (ring.write(input, 4) != ouroboros::status::k_ok)
    {
        return 1;
    }
    int output[4] = {};
    if (ring.read(output, 4) != ouroboros::status::k_ok)
    {
        return 1;
    }
    if (output[3] != 40)
    {
        return 1;
    }
    std::cout << "bulk_transfer 4\n";
    return 0;
}
