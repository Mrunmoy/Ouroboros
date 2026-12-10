// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"
#include "ouroboros/version.hpp"

#include <cstdint>
#include <iostream>

int main()
{
    ouroboros::spsc_inline<std::uint32_t, 8> ring;
    if (ring.push(7) != ouroboros::status::k_ok)
    {
        return 1;
    }
    std::uint32_t value = 0;
    if (ring.pop(value) != ouroboros::status::k_ok || value != 7)
    {
        return 1;
    }
    std::cout << "consume_package ok " << ouroboros::version::k_packed << "\n";
    return 0;
}
