// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <cstdint>
#include <iostream>

int main()
{
    alignas(128) unsigned char storage[2048];
    ouroboros::spsc_view<std::uint32_t> ring;
    if (ouroboros::spsc_view<std::uint32_t>::init(storage, sizeof(storage), 16, &ring) !=
        ouroboros::status::k_ok)
    {
        return 1;
    }
    if (ring.push(99) != ouroboros::status::k_ok)
    {
        return 1;
    }
    std::uint32_t value = 0;
    if (ring.pop(value) != ouroboros::status::k_ok || value != 99)
    {
        return 1;
    }
    std::cout << "external_storage 99\n";
    return 0;
}
