// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/circular_history.hpp"
#include "ouroboros/mpsc_queue.hpp"
#include "ouroboros/spmc_queue.hpp"
#include "ouroboros/spsc_queue.hpp"

#include <cstdint>
#include <cstdio>

namespace
{

struct payload64
{
    std::uint8_t m_bytes[64];
};

template <typename Queue>
void print_sizeof(const char* name)
{
    std::printf("%s sizeof=%zu\n", name, sizeof(Queue));
}

} // namespace

int main()
{
    using namespace ouroboros;
    print_sizeof<spsc_inline<std::uint8_t, 1024, single_context, compact_layout>>(
        "spsc compact u8/1024");
    print_sizeof<spsc_inline<std::uint64_t, 1024>>("spsc isolated u64/1024");
    print_sizeof<spsc_inline<payload64, 256>>("spsc isolated payload64/256");
    print_sizeof<byte_ring<1024, single_context, compact_layout>>("byte_ring compact 1024");
    print_sizeof<mpsc_inline<std::uint64_t, 256, single_context, compact_layout>>(
        "mpsc compact u64/256");
    print_sizeof<mpsc_inline<payload64, 64>>("mpsc isolated payload64/64");
    print_sizeof<spmc_inline<std::uint64_t, 256>>("spmc isolated u64/256");
    print_sizeof<circular_history<std::uint32_t, 256>>("history u32/256");
    return 0;
}
