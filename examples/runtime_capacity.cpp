// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <cstdint>
#include <iostream>

int main()
{
    alignas(128) unsigned char storage[4096];
    ouroboros::spsc_view<std::uint32_t> ring;
    if (ouroboros::spsc_view<std::uint32_t>::init(storage, sizeof(storage), 3, &ring) !=
        ouroboros::status::k_invalid_configuration)
    {
        return 1;
    }
    if (ouroboros::spsc_view<std::uint32_t>::init(storage, sizeof(storage), 32, &ring) !=
        ouroboros::status::k_ok)
    {
        return 1;
    }
    if (ring.capacity() != 32)
    {
        return 1;
    }
    std::cout << "runtime_capacity 32\n";
    return 0;
}
