// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrumoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"
#include "ouroboros/version.hpp"

#include <cstdint>
#ifndef OUROBOROS_OBJECT_ONLY
#include <iostream>
#endif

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
    if (ouroboros::version::k_packed != 0x020001u)
    {
        return 1;
    }
#ifndef OUROBOROS_OBJECT_ONLY
    std::cout << "package_consumer ok " << ouroboros::version::k_packed << "\n";
#endif
    return 0;
}
