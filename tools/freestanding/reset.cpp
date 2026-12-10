// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <cstdint>

extern "C" std::uint32_t __bss_start;
extern "C" std::uint32_t __bss_end;

extern "C" void semihost_exit(int code)
{
    volatile int status = code;
    register int operation asm("r0") = 0x18;
    register volatile int* argument asm("r1") = &status;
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
        semihost_exit(1);
    }
    semihost_exit(0);
}

extern "C" void reset_thumb() __attribute__((naked, used));
extern "C" void reset_thumb()
{
    asm volatile("b reset");
}

__attribute__((section(".vectors"), used))
const void* g_vectors[] = {
    reinterpret_cast<const void*>(0x20020000u),
    reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(reset) | 1u),
};
