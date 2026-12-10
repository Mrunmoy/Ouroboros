// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
//
// Runs inside the ThreadX Linux port. tools/run_threadx.sh builds it outside
// the ThreadX tree.

#include "ouroboros/spsc_queue.hpp"

extern "C"
{
#include "tx_api.h"
}

#include <cstdlib>

namespace
{

TX_THREAD g_thread;
unsigned char g_stack[8192];
ouroboros::spsc_inline<int, 16> g_ring;

extern "C" void ouroboros_entry(ULONG)
{
    if (g_ring.push(11) != ouroboros::status::k_ok)
    {
        std::_Exit(2);
    }
    int value = 0;
    if (g_ring.pop(value) != ouroboros::status::k_ok || value != 11)
    {
        std::_Exit(3);
    }
    std::_Exit(0);
}

} // namespace

extern "C" void tx_application_define(void*)
{
    CHAR name[] = "ouroboros";
    const UINT created = tx_thread_create(&g_thread, name, ouroboros_entry, 0, g_stack,
                                          sizeof(g_stack), 1, 1, TX_NO_TIME_SLICE, TX_AUTO_START);
    if (created != TX_SUCCESS)
    {
        std::_Exit(4);
    }
}

int main()
{
    tx_kernel_enter();
    return 1;
}
