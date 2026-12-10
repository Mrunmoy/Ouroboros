// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/circular_history.hpp"

#include <iostream>

int main()
{
    ouroboros::circular_history<int, 4> history;
    for (int value = 1; value <= 6; ++value)
    {
        if (history.write(value) != ouroboros::status::k_ok)
        {
            return 1;
        }
    }
    int copied[4] = {};
    std::uint32_t count = 0;
    if (history.copy_chronological(copied, 4, &count) != ouroboros::status::k_ok || count != 4)
    {
        return 1;
    }
    if (copied[0] != 3 || copied[3] != 6)
    {
        return 1;
    }
    std::cout << "circular_history 3 4 5 6\n";
    return 0;
}
