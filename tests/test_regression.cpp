// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/layout.hpp"
#include "ouroboros/mpsc_queue.hpp"
#include "ouroboros/spmc_queue.hpp"
#include "ouroboros/spsc_queue.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

namespace
{

TEST(Regression, SpscCapacityOnePreservesTheOnlySlot)
{
    ouroboros::spsc_inline<int, 1> ring;
    ASSERT_EQ(ring.push(4), ouroboros::status::k_ok);
    EXPECT_EQ(ring.push(5), ouroboros::status::k_full);
    int value = 0;
    ASSERT_EQ(ring.pop(value), ouroboros::status::k_ok);
    EXPECT_EQ(value, 4);
    EXPECT_EQ(ring.pop(value), ouroboros::status::k_empty);
}

TEST(Regression, ZeroCountReservationIsRejected)
{
    ouroboros::spsc_inline<int, 8> ring;
    ouroboros::spsc_inline<int, 8>::write_reservation reservation;
    EXPECT_EQ(ring.reserve_write(0, &reservation), ouroboros::status::k_invalid_operation);
    EXPECT_FALSE(reservation.active());
}

TEST(Regression, ByteStreamKeepsEmbeddedZeros)
{
    ouroboros::byte_ring<16> ring;
    const std::uint8_t input[] = {0, 1, 0, 2, 0};
    ASSERT_EQ(ring.write(input, 5), ouroboros::status::k_ok);
    std::uint8_t output[5] = {9, 9, 9, 9, 9};
    ASSERT_EQ(ring.read(output, 5), ouroboros::status::k_ok);
    EXPECT_EQ(std::memcmp(input, output, 5), 0);
}

struct packet
{
    std::uint32_t sequence;
    std::uint16_t flags;
    std::uint8_t payload[6];
};

TEST(Regression, StructRoundTripPreservesPaddingBytes)
{
    ouroboros::spsc_inline<packet, 4> ring;
    packet item{};
    item.sequence = 0x11223344u;
    item.flags = 0xABCDu;
    item.payload[0] = 0;
    item.payload[5] = 7;
    ASSERT_EQ(ring.push(item), ouroboros::status::k_ok);
    packet out{};
    ASSERT_EQ(ring.pop(out), ouroboros::status::k_ok);
    EXPECT_EQ(std::memcmp(&item, &out, sizeof(packet)), 0);
}

TEST(Regression, BulkWrapMatchesOrder)
{
    ouroboros::spsc_inline<int, 8> ring;
    ASSERT_EQ(ring.rebase_if_idle(6), ouroboros::status::k_ok);
    const int input[] = {1, 2, 3, 4};
    ASSERT_EQ(ring.write(input, 4), ouroboros::status::k_ok);
    int output[4] = {};
    ASSERT_EQ(ring.read(output, 4), ouroboros::status::k_ok);
    EXPECT_EQ(output[0], 1);
    EXPECT_EQ(output[3], 4);
}

TEST(Regression, WideCacheLineStillTransfers)
{
    ouroboros::spsc_inline<int, 8, ouroboros::atomic_concurrent, ouroboros::isolated_layout_128>
        ring;
    ASSERT_EQ(ring.push(9), ouroboros::status::k_ok);
    int value = 0;
    ASSERT_EQ(ring.pop(value), ouroboros::status::k_ok);
    EXPECT_EQ(value, 9);
    EXPECT_GE(ring.control_bytes(), 128u);
}

TEST(Regression, ResetOfIdleRingRestoresCapacity)
{
    ouroboros::spsc_inline<int, 4> ring;
    ASSERT_EQ(ring.push(1), ouroboros::status::k_ok);
    int value = 0;
    ASSERT_EQ(ring.pop(value), ouroboros::status::k_ok);
    ASSERT_EQ(ring.reset(), ouroboros::status::k_ok);
    EXPECT_EQ(ring.writable_count(), 4u);
    EXPECT_EQ(ring.readable_count(), 0u);
}

TEST(Regression, SpscConcurrentStreamStaysOrdered)
{
    ouroboros::spsc_inline<std::uint32_t, 128> ring;
    constexpr std::uint32_t k_count = 20000;
    std::thread producer(
        [&ring]
        {
            for (std::uint32_t value = 0; value < k_count; ++value)
            {
                while (ring.push(value) != ouroboros::status::k_ok)
                {
                    std::this_thread::yield();
                }
            }
        });
    for (std::uint32_t expect = 0; expect < k_count; ++expect)
    {
        std::uint32_t value = 0;
        while (ring.pop(value) != ouroboros::status::k_ok)
        {
            std::this_thread::yield();
        }
        ASSERT_EQ(value, expect);
    }
    producer.join();
}

TEST(Regression, MpscProducersDeliverEachValueOnce)
{
    ouroboros::mpsc_inline<std::uint32_t, 128> ring;
    constexpr int k_producers = 4;
    constexpr std::uint32_t k_each = 2000;
    std::vector<std::thread> producers;
    for (int index = 0; index < k_producers; ++index)
    {
        producers.emplace_back(
            [&ring, index]
            {
                for (std::uint32_t step = 0; step < k_each; ++step)
                {
                    const std::uint32_t value = step * static_cast<std::uint32_t>(k_producers) +
                                                static_cast<std::uint32_t>(index);
                    while (ring.push(value) != ouroboros::status::k_ok)
                    {
                        std::this_thread::yield();
                    }
                }
            });
    }
    std::set<std::uint32_t> seen;
    while (seen.size() < static_cast<std::size_t>(k_producers) * k_each)
    {
        std::uint32_t value = 0;
        if (ring.pop(value) == ouroboros::status::k_ok)
        {
            EXPECT_TRUE(seen.insert(value).second);
        }
        else
        {
            std::this_thread::yield();
        }
    }
    for (std::thread& producer : producers)
    {
        producer.join();
    }
    EXPECT_EQ(seen.size(), static_cast<std::size_t>(k_producers) * k_each);
}

TEST(Regression, SpmcConsumersSplitTheStreamWithoutDuplication)
{
    ouroboros::spmc_inline<std::uint32_t, 128> ring;
    constexpr std::uint32_t k_count = 4000;
    std::atomic<bool> done{false};
    std::mutex mutex;
    std::set<std::uint32_t> seen;
    std::vector<std::thread> consumers;
    for (int index = 0; index < 4; ++index)
    {
        consumers.emplace_back(
            [&]
            {
                while (!done.load(std::memory_order_acquire))
                {
                    std::uint32_t value = 0;
                    const ouroboros::status status = ring.pop(value);
                    if (status == ouroboros::status::k_ok)
                    {
                        std::lock_guard<std::mutex> lock(mutex);
                        EXPECT_TRUE(seen.insert(value).second);
                    }
                    else if (status == ouroboros::status::k_empty ||
                             status == ouroboros::status::k_contention)
                    {
                        std::this_thread::yield();
                    }
                    else
                    {
                        ADD_FAILURE();
                        return;
                    }
                }
            });
    }
    for (std::uint32_t value = 0; value < k_count; ++value)
    {
        while (ring.push(value) != ouroboros::status::k_ok)
        {
            std::this_thread::yield();
        }
    }
    while (true)
    {
        std::size_t count = 0;
        {
            std::lock_guard<std::mutex> lock(mutex);
            count = seen.size();
        }
        if (count == k_count)
        {
            break;
        }
        std::this_thread::yield();
    }
    done.store(true, std::memory_order_release);
    for (std::thread& consumer : consumers)
    {
        consumer.join();
    }
    EXPECT_EQ(seen.size(), k_count);
}

TEST(Regression, ExhaustiveCapacityFourMatchesADeque)
{
    ouroboros::spsc_inline<int, 4, ouroboros::single_context, ouroboros::compact_layout> ring;
    std::deque<int> model;
    int next = 1;
    for (int mask = 0; mask < 256; ++mask)
    {
        for (int bit = 0; bit < 8; ++bit)
        {
            if ((mask & (1 << bit)) != 0)
            {
                const ouroboros::status status = ring.push(next);
                if (model.size() == 4)
                {
                    EXPECT_EQ(status, ouroboros::status::k_full);
                }
                else
                {
                    ASSERT_EQ(status, ouroboros::status::k_ok);
                    model.push_back(next);
                    ++next;
                }
            }
            else
            {
                int value = 0;
                const ouroboros::status status = ring.pop(value);
                if (model.empty())
                {
                    EXPECT_EQ(status, ouroboros::status::k_empty);
                }
                else
                {
                    ASSERT_EQ(status, ouroboros::status::k_ok);
                    EXPECT_EQ(value, model.front());
                    model.pop_front();
                }
            }
        }
        ASSERT_EQ(ring.reset(), ouroboros::status::k_ok);
        model.clear();
        next = 1;
    }
}

} // namespace
