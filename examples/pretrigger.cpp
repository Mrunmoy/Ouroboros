// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/circular_history.hpp"
#include "ouroboros/spsc_queue.hpp"

#include <iostream>

// The application decides the trigger. The history keeps the pre-trigger window.
int main()
{
    ouroboros::circular_history<int, 8> history;
    ouroboros::spsc_inline<int, 8> post;
    for (int sample = 0; sample < 8; ++sample)
    {
        if (history.write(sample) != ouroboros::status::k_ok)
        {
            return 1;
        }
    }
    ouroboros::circular_history<int, 8>::snapshot window;
    if (history.pin(&window) != ouroboros::status::k_ok)
    {
        return 1;
    }
    for (int sample = 8; sample < 12; ++sample)
    {
        if (post.push(sample) != ouroboros::status::k_ok)
        {
            return 1;
        }
    }
    if (window.count() != 8 || window.spans().first.data[0] != 0)
    {
        return 1;
    }
    if (window.release() != ouroboros::status::k_ok)
    {
        return 1;
    }
    int value = 0;
    if (post.pop(value) != ouroboros::status::k_ok || value != 8)
    {
        return 1;
    }
    std::cout << "pretrigger window 8 post 8\n";
    return 0;
}
