// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <iostream>
#include <thread>

// POSIX stand-in for an ISR producer and a task consumer. No RTOS is started.
int main()
{
    ouroboros::spsc_inline<int, 64> ring;
    std::thread isr(
        [&ring]
        {
            for (int value = 0; value < 20; ++value)
            {
                while (ring.push(value) != ouroboros::status::k_ok)
                {
                }
            }
        });
    for (int expect = 0; expect < 20; ++expect)
    {
        int value = -1;
        while (ring.pop(value) != ouroboros::status::k_ok)
        {
        }
        if (value != expect)
        {
            isr.join();
            return 1;
        }
    }
    isr.join();
    std::cout << "isr_to_task host-simulation 20\n";
    return 0;
}
