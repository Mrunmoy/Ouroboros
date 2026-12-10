// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <iostream>

int main()
{
    ouroboros::spsc_inline<int, 8> ring;
    ouroboros::spsc_inline<int, 8>::write_reservation reservation;
    if (ring.reserve_write(3, &reservation) != ouroboros::status::k_ok)
    {
        return 1;
    }
    reservation.spans().first.data[0] = 5;
    reservation.spans().first.data[1] = 6;
    reservation.spans().first.data[2] = 7;
    if (reservation.commit(1) != ouroboros::status::k_ok)
    {
        return 1;
    }
    if (reservation.cancel() != ouroboros::status::k_ok)
    {
        return 1;
    }
    int value = 0;
    if (ring.pop(value) != ouroboros::status::k_ok || value != 5)
    {
        return 1;
    }
    if (ring.pop(value) != ouroboros::status::k_empty)
    {
        return 1;
    }
    std::cout << "partial_commit 5\n";
    return 0;
}
