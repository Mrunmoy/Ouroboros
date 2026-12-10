// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <cstdint>
#include <iostream>

struct descriptor
{
    std::uint32_t offset;
    std::uint32_t length;
    std::uint32_t pool;
};

int main()
{
    static std::uint8_t pool[32];
    pool[4] = 0x5A;
    ouroboros::spsc_inline<descriptor, 8> ring;
    if (ring.push(descriptor{4, 1, 0}) != ouroboros::status::k_ok)
    {
        return 1;
    }
    descriptor item{};
    if (ring.pop(item) != ouroboros::status::k_ok || pool[item.offset] != 0x5A)
    {
        return 1;
    }
    std::cout << "descriptor_queue 0x5A\n";
    return 0;
}
