// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/mpsc_queue.hpp"

#include <cstddef>
#include <cstdint>

static constexpr std::uint32_t k_capacity = 64;
using ring_type = ouroboros::mpsc_inline<std::uint8_t, k_capacity>;

static ring_type g_ring;

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    if (g_ring.reset() != ouroboros::status::k_ok)
    {
        __builtin_trap();
    }
    std::size_t index = 0;
    while (index < size)
    {
        const std::uint8_t op = data[index++];
        if ((op & 1u) == 0)
        {
            const ouroboros::status result = g_ring.push(op);
            if (result != ouroboros::status::k_ok && result != ouroboros::status::k_full &&
                result != ouroboros::status::k_contention)
            {
                __builtin_trap();
            }
        }
        else
        {
            std::uint8_t value = 0;
            const ouroboros::status result = g_ring.pop(value);
            if (result != ouroboros::status::k_ok && result != ouroboros::status::k_empty)
            {
                __builtin_trap();
            }
        }
        if (g_ring.readable_count() > k_capacity || g_ring.writable_count() > k_capacity)
        {
            __builtin_trap();
        }
    }
    return 0;
}
