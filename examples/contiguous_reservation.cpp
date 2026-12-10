// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <cstdint>
#include <iostream>

int main()
{
    ouroboros::byte_ring<16> ring;
    std::uint8_t seed[12] = {};
    if (ring.write(seed, 12) != ouroboros::status::k_ok)
    {
        return 1;
    }
    std::uint8_t drained[8] = {};
    if (ring.read(drained, 8) != ouroboros::status::k_ok)
    {
        return 1;
    }
    ouroboros::byte_ring<16>::write_reservation reservation;
    if (ring.reserve_write_contiguous(8, &reservation) !=
        ouroboros::status::k_insufficient_contiguous)
    {
        return 1;
    }
    if (ring.reserve_write_contiguous_partial(8, &reservation) != ouroboros::status::k_ok)
    {
        return 1;
    }
    const std::uint32_t count = reservation.count();
    if (reservation.spans().second.count != 0 || count == 0)
    {
        return 1;
    }
    if (reservation.cancel() != ouroboros::status::k_ok)
    {
        return 1;
    }
    std::cout << "contiguous_reservation " << count << "\n";
    return 0;
}
