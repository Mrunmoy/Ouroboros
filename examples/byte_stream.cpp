// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <cstdint>
#include <iostream>

int main()
{
    ouroboros::byte_ring<32> ring;
    const std::uint8_t input[] = {1, 2, 3, 4, 5};
    if (ring.write(input, 5) != ouroboros::status::k_ok)
    {
        return 1;
    }
    std::uint8_t output[5] = {};
    if (ring.read(output, 5) != ouroboros::status::k_ok)
    {
        return 1;
    }
    for (int index = 0; index < 5; ++index)
    {
        if (output[index] != input[index])
        {
            return 1;
        }
    }
    std::cout << "byte_stream 5\n";
    return 0;
}
