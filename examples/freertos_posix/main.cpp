// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
//
// One producer task and one consumer task on the FreeRTOS GCC POSIX port.
// tools/run_freertos.sh builds the pinned kernel outside this source tree.

#include "ouroboros/spsc_queue.hpp"

extern "C"
{
#include "FreeRTOS.h"
#include "task.h"
}

#include <cstdlib>

namespace
{

ouroboros::spsc_inline<int, 32> g_ring;
constexpr int k_count = 100;

extern "C" void producer(void*)
{
    for (int value = 0; value < k_count; ++value)
    {
        while (g_ring.push(value) != ouroboros::status::k_ok)
        {
            vTaskDelay(1);
        }
    }
    vTaskDelete(nullptr);
}

extern "C" void consumer(void*)
{
    for (int expect = 0; expect < k_count; ++expect)
    {
        int value = -1;
        while (g_ring.pop(value) != ouroboros::status::k_ok)
        {
            vTaskDelay(1);
        }
        if (value != expect)
        {
            std::_Exit(2);
        }
    }
    std::_Exit(0);
}

} // namespace

int main()
{
    if (xTaskCreate(producer, "producer", 8192, nullptr, 2, nullptr) != pdPASS)
    {
        return 3;
    }
    if (xTaskCreate(consumer, "consumer", 8192, nullptr, 2, nullptr) != pdPASS)
    {
        return 4;
    }
    vTaskStartScheduler();
    return 1;
}
