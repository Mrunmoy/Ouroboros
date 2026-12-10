// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
//
// Freestanding so the AArch64 cross linker does not need a glibc sysroot.
// qemu-aarch64 user mode executes it. This is not a bare-metal board run.

#include "ouroboros/spsc_queue.hpp"

namespace
{

int smoke()
{
    ouroboros::spsc_inline<unsigned, 8> ring;
    if (ring.push(1u) != ouroboros::status::k_ok)
    {
        return 1;
    }
    unsigned value = 0;
    if (ring.pop(value) != ouroboros::status::k_ok || value != 1u)
    {
        return 2;
    }
    return 0;
}

} // namespace

extern "C" void* memcpy(void* destination, const void* source, unsigned long count)
{
    auto* out = static_cast<unsigned char*>(destination);
    const auto* in = static_cast<const unsigned char*>(source);
    for (unsigned long index = 0; index < count; ++index)
    {
        out[index] = in[index];
    }
    return destination;
}

extern "C" void* memset(void* destination, int value, unsigned long count)
{
    auto* out = static_cast<unsigned char*>(destination);
    for (unsigned long index = 0; index < count; ++index)
    {
        out[index] = static_cast<unsigned char>(value);
    }
    return destination;
}

extern "C" void _start()
{
    const int result = smoke();
    register long code asm("x0") = result;
    register long number asm("x8") = 93;
    asm volatile("svc #0" : : "r"(code), "r"(number) : "memory");
    __builtin_unreachable();
}
