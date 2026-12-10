// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <cstddef>
#include <cstdint>

static constexpr std::uint32_t k_capacity = 256;
using ring_type = ouroboros::spsc_inline<std::uint8_t, k_capacity>;

static ring_type g_ring;

static void check_invariants()
{
    const std::uint32_t readable = g_ring.readable_count();
    const std::uint32_t writable = g_ring.writable_count();
    if (readable + writable != k_capacity)
    {
        __builtin_trap();
    }
}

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
        switch (op & 0x07)
        {
        case 0:
        {
            if (index >= size)
            {
                break;
            }
            const ouroboros::status result = g_ring.push(data[index++]);
            if (result != ouroboros::status::k_ok && result != ouroboros::status::k_full)
            {
                __builtin_trap();
            }
            break;
        }
        case 1:
        {
            std::uint8_t value = 0;
            const ouroboros::status result = g_ring.pop(value);
            if (result != ouroboros::status::k_ok && result != ouroboros::status::k_empty)
            {
                __builtin_trap();
            }
            break;
        }
        case 2:
        {
            if (index >= size)
            {
                break;
            }
            const std::uint8_t count = static_cast<std::uint8_t>((data[index++] % 32u) + 1u);
            const std::uint32_t available =
                (size - index < count) ? static_cast<std::uint32_t>(size - index) : count;
            if (available > 0)
            {
                const ouroboros::status result = g_ring.write(data + index, available);
                if (result != ouroboros::status::k_ok && result != ouroboros::status::k_full)
                {
                    __builtin_trap();
                }
                index += available;
            }
            break;
        }
        case 3:
        {
            std::uint8_t buffer[32];
            const ouroboros::status result = g_ring.read(buffer, 8);
            if (result != ouroboros::status::k_ok && result != ouroboros::status::k_empty)
            {
                __builtin_trap();
            }
            break;
        }
        default:
        {
            const ouroboros::status result = g_ring.reset();
            if (result != ouroboros::status::k_ok)
            {
                __builtin_trap();
            }
            break;
        }
        }
        check_invariants();
    }
    return 0;
}
