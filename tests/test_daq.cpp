// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/spsc_queue.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

namespace
{

struct record
{
    std::uint32_t sequence;
    std::uint32_t checksum;
    std::uint8_t payload[8];
};

static_assert(sizeof(record) == 16, "DAQ record is 16 bytes so 160 KiB/s is 10240 records/s");

constexpr std::uint32_t k_records_per_second = (160u * 1024u) / sizeof(record);
constexpr auto k_interval = std::chrono::nanoseconds(1000000000ull / k_records_per_second);

record make_record(std::uint32_t sequence)
{
    record item{};
    item.sequence = sequence;
    for (std::uint8_t& byte : item.payload)
    {
        byte = static_cast<std::uint8_t>(sequence);
    }
    item.checksum = sequence * 0x01000193u;
    return item;
}

bool valid(const record& item)
{
    record expected = make_record(item.sequence);
    return item.checksum == expected.checksum &&
           std::memcmp(item.payload, expected.payload, sizeof(item.payload)) == 0;
}

struct daq_result
{
    std::uint64_t accepted{0};
    std::uint64_t rejected{0};
    std::uint64_t consumed{0};
    std::uint64_t attempted{0};
    std::uint64_t unexpected{0};
    std::uint32_t last_sequence{0};
    bool ordered{true};
};

template <std::uint32_t Capacity>
daq_result run_daq(std::chrono::milliseconds producer_time,
                   std::chrono::milliseconds stall,
                   int stall_count)
{
    using ring_type = ouroboros::spsc_inline<record, Capacity>;
    auto ring = std::make_unique<ring_type>();
    ouroboros::spsc_inline<std::uint32_t, 8> side;
    EXPECT_EQ(side.push(1u), ouroboros::status::k_ok);

    daq_result result;
    std::atomic<std::uint64_t> unexpected{0};
    std::atomic<bool> producer_done{false};
    const auto start = std::chrono::steady_clock::now();

    std::thread producer(
        [&]
        {
            auto next = start;
            std::uint32_t sequence = 0;
            typename ring_type::write_reservation reservation;
            while (std::chrono::steady_clock::now() < start + producer_time)
            {
                if (std::chrono::steady_clock::now() < next)
                {
                    std::this_thread::sleep_until(next);
                }
                const ouroboros::status claimed = ring->reserve_write(1, &reservation);
                if (claimed == ouroboros::status::k_full)
                {
                    ++result.rejected;
                }
                else if (claimed != ouroboros::status::k_ok)
                {
                    ++unexpected;
                }
                else
                {
                    reservation.spans().first.data[0] = make_record(sequence);
                    const ouroboros::status committed = reservation.commit(1);
                    if (committed != ouroboros::status::k_ok)
                    {
                        ++unexpected;
                    }
                    else
                    {
                        ++result.accepted;
                    }
                }
                ++sequence;
                ++result.attempted;
                next += k_interval;
            }
            producer_done.store(true, std::memory_order_release);
        });

    std::uint32_t previous = 0;
    bool have_previous = false;
    typename ring_type::read_reservation reservation;
    auto drain_ready = [&] {
        while (ring->readable_count() != 0 || reservation.active())
        {
            if (!reservation.active())
            {
                const ouroboros::status claimed =
                    ring->reserve_read_contiguous_partial(32, &reservation);
                if (claimed == ouroboros::status::k_empty)
                {
                    break;
                }
                if (claimed != ouroboros::status::k_ok)
                {
                    ++unexpected;
                    return;
                }
            }
            const auto spans = reservation.spans();
            const record* parts[2] = {spans.first.data, spans.second.data};
            const std::uint32_t counts[2] = {spans.first.count, spans.second.count};
            for (int part = 0; part < 2; ++part)
            {
                for (std::uint32_t index = 0; index < counts[part]; ++index)
                {
                    const record& item = parts[part][index];
                    if (!valid(item))
                    {
                        ++unexpected;
                        result.ordered = false;
                    }
                    if (have_previous && item.sequence <= previous)
                    {
                        result.ordered = false;
                        ++unexpected;
                    }
                    previous = item.sequence;
                    have_previous = true;
                    ++result.consumed;
                }
            }
            result.last_sequence = previous;
            if (reservation.release(reservation.count()) != ouroboros::status::k_ok)
            {
                ++unexpected;
                return;
            }
        }
    };

    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    for (int stall_index = 0; stall_index < stall_count; ++stall_index)
    {
        std::this_thread::sleep_for(stall);
        drain_ready();
    }
    while (!producer_done.load(std::memory_order_acquire) || ring->readable_count() != 0 ||
           reservation.active())
    {
        drain_ready();
        if (!producer_done.load(std::memory_order_acquire) && ring->readable_count() == 0)
        {
            std::this_thread::yield();
        }
    }

    producer.join();
    std::uint32_t side_value = 0;
    EXPECT_EQ(side.pop(side_value), ouroboros::status::k_ok);
    EXPECT_EQ(side_value, 1u);
    EXPECT_EQ(side.push(2u), ouroboros::status::k_ok);
    EXPECT_EQ(side.pop(side_value), ouroboros::status::k_ok);
    EXPECT_EQ(side_value, 2u);
    result.unexpected = unexpected.load();
    return result;
}

TEST(DaqAcceptance, SufficientCapacityIsLossless)
{
    const daq_result result = run_daq<32768>(std::chrono::milliseconds(8000),
                                             std::chrono::milliseconds(2500), 2);
    EXPECT_EQ(result.unexpected, 0u);
    EXPECT_TRUE(result.ordered);
    EXPECT_EQ(result.rejected, 0u);
    EXPECT_EQ(result.consumed, result.accepted);
    EXPECT_EQ(result.accepted + result.rejected, result.attempted);
    EXPECT_GT(result.accepted, 10240u);
}

TEST(DaqAcceptance, InsufficientCapacityReportsFullAndRecovers)
{
    const daq_result result =
        run_daq<4096>(std::chrono::milliseconds(8000), std::chrono::milliseconds(2500), 2);
    EXPECT_EQ(result.unexpected, 0u);
    EXPECT_TRUE(result.ordered);
    EXPECT_GT(result.rejected, 1000u);
    EXPECT_EQ(result.consumed, result.accepted);
    EXPECT_EQ(result.accepted + result.rejected, result.attempted);
    EXPECT_GT(result.accepted, 4096u);
}

} // namespace
