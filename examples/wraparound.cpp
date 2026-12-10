// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <iostream>

int main()
{
    ouroboros::spsc_inline<int, 8> ring;
    if (ring.rebase_if_idle(6) != ouroboros::status::k_ok)
    {
        return 1;
    }
    ouroboros::spsc_inline<int, 8>::write_reservation reservation;
    if (ring.reserve_write(4, &reservation) != ouroboros::status::k_ok)
    {
        return 1;
    }
    const auto spans = reservation.spans();
    if (spans.first.count != 2 || spans.second.count != 2)
    {
        return 1;
    }
    spans.first.data[0] = 1;
    spans.first.data[1] = 2;
    spans.second.data[0] = 3;
    spans.second.data[1] = 4;
    if (reservation.commit(4) != ouroboros::status::k_ok)
    {
        return 1;
    }
    int output[4] = {};
    if (ring.read(output, 4) != ouroboros::status::k_ok || output[3] != 4)
    {
        return 1;
    }
    std::cout << "wraparound 1 2 3 4\n";
    return 0;
}
