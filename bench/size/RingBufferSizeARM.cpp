// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
//
// Freestanding size instantiation. Compile with C++20, -ffreestanding,
// -fno-exceptions and -fno-rtti. single_context avoids a libatomic dependency
// on Cortex-M0. atomic_concurrent is instantiated only when the target
// provides lock-free 32-bit atomics.

#include "ouroboros/mpsc_queue.hpp"
#include "ouroboros/spmc_queue.hpp"
#include "ouroboros/spsc_queue.hpp"

#include <cstdint>

namespace
{

volatile std::uint32_t g_sink __attribute__((used));

__attribute__((used)) void compact_ops()
{
    ouroboros::spsc_inline<std::uint8_t, 64, ouroboros::single_context, ouroboros::compact_layout>
        ring;
    g_sink = static_cast<std::uint32_t>(ring.push(0xABu) == ouroboros::status::k_ok);
    std::uint8_t value = 0;
    g_sink = static_cast<std::uint32_t>(ring.pop(value) == ouroboros::status::k_ok);
    g_sink = value;
}

__attribute__((used)) void mpsc_ops()
{
    ouroboros::mpsc_inline<std::uint32_t, 16, ouroboros::single_context, ouroboros::compact_layout>
        ring;
    g_sink = static_cast<std::uint32_t>(ring.push(1u) == ouroboros::status::k_ok);
}

__attribute__((used)) void spmc_ops()
{
    ouroboros::spmc_inline<std::uint32_t, 16, ouroboros::single_context, ouroboros::compact_layout>
        ring;
    g_sink = static_cast<std::uint32_t>(ring.push(2u) == ouroboros::status::k_ok);
}

} // namespace
