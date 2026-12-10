// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <cstddef>
#include <cstdint>

extern "C" void* memcpy(void* destination, const void* source, std::size_t count)
{
    auto* out = static_cast<unsigned char*>(destination);
    const auto* in = static_cast<const unsigned char*>(source);
    for (std::size_t index = 0; index < count; ++index)
    {
        out[index] = in[index];
    }
    return destination;
}

extern "C" void* memset(void* destination, int value, std::size_t count)
{
    auto* out = static_cast<unsigned char*>(destination);
    for (std::size_t index = 0; index < count; ++index)
    {
        out[index] = static_cast<unsigned char>(value);
    }
    return destination;
}

extern "C" std::uint32_t __bss_start;
extern "C" std::uint32_t __bss_end;

extern "C" void semihost_exit(int code)
{
    // Legacy SYS_EXIT takes the reason in r1, not a pointer. QEMU treats
    // ADP_Stopped_ApplicationExit as a successful process exit.
    const int reason = code == 0 ? 0x20026 : 0x20027;
    register int operation asm("r0") = 0x18;
    register int argument asm("r1") = reason;
    asm volatile("bkpt 0xAB" : : "r"(operation), "r"(argument) : "memory");
}

extern "C" void reset()
{
    for (std::uint32_t* cursor = &__bss_start; cursor < &__bss_end; ++cursor)
    {
        *cursor = 0;
    }
    ouroboros::spsc_inline<unsigned, 8, ouroboros::single_context, ouroboros::compact_layout> ring;
    unsigned value = 0;
    if (ring.push(1u) != ouroboros::status::k_ok || ring.pop(value) != ouroboros::status::k_ok ||
        value != 1u)
    {
        semihost_exit(3);
    }
    semihost_exit(0);
}

