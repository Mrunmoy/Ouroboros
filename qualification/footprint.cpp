// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/circular_history.hpp"
#include "ouroboros/mpsc_queue.hpp"
#include "ouroboros/spmc_queue.hpp"
#include "ouroboros/spsc_queue.hpp"

#include <cstddef>
#include <cstdint>
#include <iostream>

template <typename Queue>
void report(const char* name, std::size_t payload)
{
    const std::size_t storage = Queue::storage_bytes();
    const std::size_t overhead = storage - payload;
    std::cout << name << " storage=" << storage << " payload=" << payload
              << " overhead=" << overhead << "\n";
}

int main()
{
    using namespace ouroboros;
    report<spsc_inline<std::uint8_t, 256, single_context, compact_layout>>("spsc compact u8/256",
                                                                           256);
    report<spsc_inline<std::uint8_t, 256>>("spsc isolated u8/256", 256);
    report<spsc_inline<std::uint32_t, 1024, single_context, compact_layout>>(
        "spsc compact u32/1024", 1024 * sizeof(std::uint32_t));
    report<spsc_inline<std::uint32_t, 1024>>("spsc isolated u32/1024",
                                             1024 * sizeof(std::uint32_t));
    report<mpsc_inline<std::uint32_t, 256, single_context, compact_layout>>(
        "mpsc compact u32/256", 256 * sizeof(std::uint32_t));
    report<mpsc_inline<std::uint32_t, 256>>("mpsc isolated u32/256", 256 * sizeof(std::uint32_t));
    report<spmc_inline<std::uint32_t, 256>>("spmc isolated u32/256", 256 * sizeof(std::uint32_t));
    report<circular_history<std::uint32_t, 256>>("history u32/256", 256 * sizeof(std::uint32_t));
    std::cout << "mpsc slot=" << mpsc_inline<std::uint32_t, 8>::slot_bytes() << "\n";
    std::cout << "spsc compact control="
              << spsc_inline<std::uint8_t, 16, single_context, compact_layout>::control_bytes()
              << "\n";
    std::cout << "spsc isolated control=" << spsc_inline<std::uint8_t, 16>::control_bytes() << "\n";
    std::cout << "external u32/1024 bytes=" << spsc_view<std::uint32_t>::bytes_required(1024)
              << "\n";
    return 0;
}
