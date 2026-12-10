// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <iostream>

int main()
{
    ouroboros::spsc_inline<int, 8> ring;
    ouroboros::spsc_inline<int, 8>::write_reservation writer;
    if (ring.reserve_write(2, &writer) != ouroboros::status::k_ok)
    {
        return 1;
    }
    writer.spans().first.data[0] = 1;
    writer.spans().first.data[1] = 2;
    if (writer.commit(2) != ouroboros::status::k_ok)
    {
        return 1;
    }
    ouroboros::spsc_inline<int, 8>::read_reservation reader;
    if (ring.reserve_read(2, &reader) != ouroboros::status::k_ok)
    {
        return 1;
    }
    if (reader.spans().first.data[0] != 1 || reader.spans().first.data[1] != 2)
    {
        return 1;
    }
    if (reader.release(2) != ouroboros::status::k_ok)
    {
        return 1;
    }
    std::cout << "zero_copy 1 2\n";
    return 0;
}
