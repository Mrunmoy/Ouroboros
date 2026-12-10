// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/cache_maintenance.hpp"
#include "ouroboros/spsc_queue.hpp"

#include <cstdint>
#include <iostream>

// Simulated peripheral-to-memory completion. This does not program a DMA controller.
void ignore_cache(void*, std::size_t, void*) {}

int main()
{
    ouroboros::byte_ring<64> ring;
    ouroboros::byte_ring<64>::write_reservation reservation;
    if (ring.reserve_write_contiguous(16, &reservation) != ouroboros::status::k_ok)
    {
        return 1;
    }
    ouroboros::cache_ops ops{ignore_cache, ignore_cache, nullptr, 16};
    if (ouroboros::invalidate_for_device_write(reservation.spans().first, ops) !=
        ouroboros::status::k_ok)
    {
        return 1;
    }
    if (reservation.mark_external() != ouroboros::status::k_ok)
    {
        return 1;
    }
    reservation.spans().first.data[0] = 0x11;
    if (reservation.cancel() != ouroboros::status::k_device_owned)
    {
        return 1;
    }
    if (reservation.complete_after_quiesce(1) != ouroboros::status::k_ok)
    {
        return 1;
    }
    std::uint8_t value = 0;
    if (ring.read(&value, 1) != ouroboros::status::k_ok || value != 0x11)
    {
        return 1;
    }
    std::cout << "dma_receive simulated 0x11\n";
    return 0;
}
