// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/circular_history.hpp"
#include "ouroboros/mpsc_queue.hpp"
#include "ouroboros/spmc_queue.hpp"
#include "ouroboros/spsc_queue.hpp"

// Instantiations compiled without exceptions or RTTI so tools/check_no_alloc.py
// can reject heap and exception symbols. Not a hosted program.

static unsigned g_sink = 0;

extern "C" void ouroboros_instantiate()
{
    static ouroboros::spsc_inline<unsigned, 8, ouroboros::single_context, ouroboros::compact_layout>
        compact;
    static ouroboros::spsc_inline<unsigned, 8> isolated;
    static ouroboros::mpsc_inline<unsigned, 8, ouroboros::single_context, ouroboros::compact_layout>
        mpsc;
    static ouroboros::spmc_inline<unsigned, 8, ouroboros::single_context, ouroboros::compact_layout>
        spmc;
    static ouroboros::circular_history<unsigned, 8> history;
    const unsigned value = 1;
    if (compact.push(value) == ouroboros::status::k_ok)
    {
        g_sink = value;
    }
    if (isolated.push(value) == ouroboros::status::k_ok)
    {
        g_sink = value;
    }
    if (mpsc.push(value) == ouroboros::status::k_ok)
    {
        g_sink = value;
    }
    if (spmc.push(value) == ouroboros::status::k_ok)
    {
        g_sink = value;
    }
    if (history.write(value) == ouroboros::status::k_ok)
    {
        g_sink = value;
    }
}
