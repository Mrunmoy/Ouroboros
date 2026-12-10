// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <cstdint>
#include <iostream>

int main()
{
    ouroboros::byte_ring<32> ring;
    const std::uint8_t payload[] = {9, 8, 7, 6};
    if (ring.write(payload, 4) != ouroboros::status::k_ok)
    {
        return 1;
    }
    ouroboros::byte_ring<32>::read_reservation reservation;
    if (ring.reserve_read_contiguous(4, &reservation) != ouroboros::status::k_ok)
    {
        return 1;
    }
    if (reservation.mark_external() != ouroboros::status::k_ok)
    {
        return 1;
    }
    if (reservation.spans().first.data[0] != 9)
    {
        return 1;
    }
    if (reservation.complete_after_quiesce(4) != ouroboros::status::k_ok)
    {
        return 1;
    }
    std::cout << "dma_transmit simulated 4\n";
    return 0;
}
