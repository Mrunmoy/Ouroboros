// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <iostream>

int main()
{
    ouroboros::byte_ring<32> ring;
    ouroboros::byte_ring<32>::write_reservation reservation;
    if (ring.reserve_write(8, &reservation) != ouroboros::status::k_ok)
    {
        return 1;
    }
    if (reservation.mark_external() != ouroboros::status::k_ok)
    {
        return 1;
    }
    if (reservation.cancel() != ouroboros::status::k_device_owned)
    {
        return 1;
    }
    if (reservation.complete_after_quiesce(0) != ouroboros::status::k_ok)
    {
        return 1;
    }
    if (ring.writable_count() != 32)
    {
        return 1;
    }
    std::cout << "dma_cancel quiesced\n";
    return 0;
}
