// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#include "ouroboros/circular_history.hpp"
#include "ouroboros/detail/cursor.hpp"
#include "ouroboros/mpsc_queue.hpp"
#include "ouroboros/spmc_queue.hpp"
#include "ouroboros/spsc_queue.hpp"
#include "ouroboros/version.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <deque>
#include <thread>
#include <vector>

namespace
{

TEST(CursorRelation, StaleCursorIsAheadRatherThanFull)
{
    const auto relation = ouroboros::detail::relate_cursor(0u, 0x80000000u, 16u);
    EXPECT_EQ(relation, ouroboros::detail::cursor_relation::k_ahead);
}

TEST(CursorRelation, OneLapBehindIsOccupied)
{
    const auto relation = ouroboros::detail::relate_cursor(8u, 1u, 8u);
    EXPECT_EQ(relation, ouroboros::detail::cursor_relation::k_behind);
}

TEST(SpscQueue, FifoMatchesReference)
{
    ouroboros::spsc_inline<std::uint32_t, 8> ring;
    std::deque<std::uint32_t> model;
    for (std::uint32_t value = 0; value < 30; ++value)
    {
        if (ring.writable_count() == 0)
        {
            std::uint32_t out = 0;
            ASSERT_EQ(ring.pop(out), ouroboros::status::k_ok);
            ASSERT_FALSE(model.empty());
            EXPECT_EQ(out, model.front());
            model.pop_front();
        }
        ASSERT_EQ(ring.push(value), ouroboros::status::k_ok);
        model.push_back(value);
    }
    while (ring.readable_count() != 0)
    {
        std::uint32_t out = 0;
        ASSERT_EQ(ring.pop(out), ouroboros::status::k_ok);
        EXPECT_EQ(out, model.front());
        model.pop_front();
    }
    EXPECT_TRUE(model.empty());
}

TEST(SpscQueue, FullPreservesUnreadData)
{
    ouroboros::spsc_inline<int, 4> ring;
    for (int value = 0; value < 4; ++value)
    {
        ASSERT_EQ(ring.push(value), ouroboros::status::k_ok);
    }
    EXPECT_EQ(ring.push(99), ouroboros::status::k_full);
    int out = -1;
    ASSERT_EQ(ring.pop(out), ouroboros::status::k_ok);
    EXPECT_EQ(out, 0);
}

TEST(SpscQueue, ZeroCopyWrapPartialCommitAndCancel)
{
    ouroboros::spsc_inline<std::uint8_t, 8> ring;
    ASSERT_EQ(ring.rebase_if_idle(6), ouroboros::status::k_ok);

    ouroboros::spsc_write_reservation<std::uint8_t, ouroboros::atomic_concurrent,
                                      ouroboros::isolated_layout>
        reservation;
    ASSERT_EQ(ring.reserve_write(4, &reservation), ouroboros::status::k_ok);
    const auto spans = reservation.spans();
    ASSERT_EQ(spans.first.count, 2u);
    ASSERT_EQ(spans.second.count, 2u);
    spans.first.data[0] = 1;
    spans.first.data[1] = 2;
    spans.second.data[0] = 3;
    spans.second.data[1] = 4;
    ASSERT_EQ(reservation.commit(3), ouroboros::status::k_ok);
    EXPECT_EQ(reservation.count(), 1u);
    ASSERT_EQ(reservation.cancel(), ouroboros::status::k_ok);

    std::uint8_t out[4] = {};
    std::uint32_t read_count = 0;
    ASSERT_EQ(ring.read_partial(out, 4, &read_count), ouroboros::status::k_ok);
    EXPECT_EQ(read_count, 3u);
    EXPECT_EQ(out[0], 1);
    EXPECT_EQ(out[1], 2);
    EXPECT_EQ(out[2], 3);
}

TEST(SpscQueue, UnpublishedDataIsNotReadableAndUnreleasedIsNotReusable)
{
    ouroboros::spsc_inline<int, 4> ring;
    ouroboros::spsc_inline<int, 4>::write_reservation write;
    ASSERT_EQ(ring.reserve_write(2, &write), ouroboros::status::k_ok);
    int probe = 0;
    EXPECT_EQ(ring.pop(probe), ouroboros::status::k_empty);
    auto spans = write.spans();
    spans.first.data[0] = 7;
    spans.first.data[1] = 8;
    ASSERT_EQ(write.commit(2), ouroboros::status::k_ok);

    ouroboros::spsc_inline<int, 4>::read_reservation read;
    ASSERT_EQ(ring.reserve_read(2, &read), ouroboros::status::k_ok);
    EXPECT_EQ(ring.push(1), ouroboros::status::k_ok);
    EXPECT_EQ(ring.push(2), ouroboros::status::k_ok);
    EXPECT_EQ(ring.push(3), ouroboros::status::k_full);
    ASSERT_EQ(read.release(2), ouroboros::status::k_ok);
    ASSERT_EQ(ring.push(3), ouroboros::status::k_ok);
}

TEST(SpscQueue, StaleReservationAndExternalOwnership)
{
    ouroboros::spsc_inline<int, 4> ring;
    ouroboros::spsc_inline<int, 4>::write_reservation write;
    ASSERT_EQ(ring.reserve_write(1, &write), ouroboros::status::k_ok);
    ouroboros::spsc_inline<int, 4>::write_reservation second;
    EXPECT_EQ(ring.reserve_write(1, &second), ouroboros::status::k_invalid_operation);
    ASSERT_EQ(write.mark_external(), ouroboros::status::k_ok);
    EXPECT_EQ(write.cancel(), ouroboros::status::k_device_owned);
    EXPECT_EQ(write.commit(1), ouroboros::status::k_device_owned);
    write.spans().first.data[0] = 42;
    ASSERT_EQ(write.complete_after_quiesce(1), ouroboros::status::k_ok);
    EXPECT_EQ(write.commit(1), ouroboros::status::k_invalid_reservation);
    int out = 0;
    ASSERT_EQ(ring.pop(out), ouroboros::status::k_ok);
    EXPECT_EQ(out, 42);
}

TEST(SpscQueue, AbandonedExternalReservationStaysPinned)
{
    ouroboros::spsc_inline<int, 4> ring;
    {
        ouroboros::spsc_inline<int, 4>::write_reservation write;
        ASSERT_EQ(ring.reserve_write(2, &write), ouroboros::status::k_ok);
        ASSERT_EQ(write.mark_external(), ouroboros::status::k_ok);
    }
    EXPECT_EQ(ring.fault(), ouroboros::status::k_device_owned);
    EXPECT_EQ(ring.push(1), ouroboros::status::k_device_owned);
    ASSERT_EQ(ring.recover_producer(0), ouroboros::status::k_ok);
    EXPECT_EQ(ring.fault(), ouroboros::status::k_ok);
    EXPECT_EQ(ring.writable_count(), 4u);
    EXPECT_EQ(ring.push(1), ouroboros::status::k_ok);
}

TEST(SpscQueue, ContiguousExhaustionDoesNotClaim)
{
    ouroboros::byte_ring<8> ring;
    std::uint8_t bytes[6] = {1, 2, 3, 4, 5, 6};
    ASSERT_EQ(ring.write(bytes, 6), ouroboros::status::k_ok);
    std::uint8_t drained[4] = {};
    ASSERT_EQ(ring.read(drained, 4), ouroboros::status::k_ok);
    ouroboros::byte_ring<8>::write_reservation reservation;
    EXPECT_EQ(ring.reserve_write_contiguous(4, &reservation),
              ouroboros::status::k_insufficient_contiguous);
    EXPECT_FALSE(reservation.active());
    ASSERT_EQ(ring.reserve_write_contiguous_partial(4, &reservation), ouroboros::status::k_ok);
    EXPECT_EQ(reservation.count(), 2u);
    ASSERT_EQ(reservation.cancel(), ouroboros::status::k_ok);
}

TEST(SpscQueue, RolloverPreservesOrder)
{
    ouroboros::spsc_inline<std::uint32_t, 4> ring;
    ASSERT_EQ(ring.rebase_if_idle(0xfffffffdu), ouroboros::status::k_ok);
    for (std::uint32_t value = 0; value < 10; ++value)
    {
        ASSERT_EQ(ring.push(value), ouroboros::status::k_ok);
        std::uint32_t out = 99;
        ASSERT_EQ(ring.pop(out), ouroboros::status::k_ok);
        EXPECT_EQ(out, value);
    }
}

TEST(SpscQueue, ResetRejectedWhileReserved)
{
    ouroboros::spsc_inline<int, 4> ring;
    ouroboros::spsc_inline<int, 4>::write_reservation write;
    ASSERT_EQ(ring.reserve_write(1, &write), ouroboros::status::k_ok);
    EXPECT_EQ(ring.reset(), ouroboros::status::k_invalid_operation);
    ASSERT_EQ(write.cancel(), ouroboros::status::k_ok);
    EXPECT_EQ(ring.reset(), ouroboros::status::k_ok);
}

TEST(SpscView, RejectsNonPowerOfTwoAndAttachesWithoutReset)
{
    alignas(128) unsigned char region[4096];
    ouroboros::spsc_view<std::uint32_t> view;
    EXPECT_EQ(ouroboros::spsc_view<std::uint32_t>::init(region, sizeof(region), 3, &view),
              ouroboros::status::k_invalid_configuration);
    ASSERT_EQ(ouroboros::spsc_view<std::uint32_t>::init(region, sizeof(region), 8, &view),
              ouroboros::status::k_ok);
    ASSERT_EQ(view.push(11), ouroboros::status::k_ok);

    ouroboros::spsc_view<std::uint32_t> attached;
    ASSERT_EQ(ouroboros::spsc_view<std::uint32_t>::attach(region, sizeof(region), &attached),
              ouroboros::status::k_ok);
    EXPECT_EQ(attached.data(), view.data());
    std::uint32_t out = 0;
    ASSERT_EQ(attached.pop(out), ouroboros::status::k_ok);
    EXPECT_EQ(out, 11u);
}

TEST(MpscQueue, CapacityOneDoesNotOverwrite)
{
    ouroboros::mpsc_inline<int, 1> ring;
    ASSERT_EQ(ring.push(1), ouroboros::status::k_ok);
    EXPECT_EQ(ring.push(2), ouroboros::status::k_full);
    int out = 0;
    ASSERT_EQ(ring.pop(out), ouroboros::status::k_ok);
    EXPECT_EQ(out, 1);
}

TEST(MpscQueue, RolloverAndOrdering)
{
    ouroboros::mpsc_inline<int, 4> ring;
    ASSERT_EQ(ring.rebase_if_idle(0xfffffff0u), ouroboros::status::k_ok);
    for (int value = 0; value < 20; ++value)
    {
        ASSERT_EQ(ring.push(value), ouroboros::status::k_ok);
        int out = -1;
        ASSERT_EQ(ring.pop(out), ouroboros::status::k_ok);
        EXPECT_EQ(out, value);
    }
}

struct PauseHook
{
    static std::atomic<int> gate;

    static bool allow_attempt()
    {
        return true;
    }

    static void after_claim()
    {
        while (gate.load(std::memory_order_acquire) == 0)
        {
            std::this_thread::yield();
        }
    }

    static void before_publish() {}
};

std::atomic<int> PauseHook::gate{0};

TEST(MpscQueue, PreemptedProducerHidesLaterPublication)
{
    ouroboros::mpsc_inline<int, 8, ouroboros::atomic_concurrent, ouroboros::isolated_layout,
                           PauseHook>
        ring;
    PauseHook::gate.store(0);
    std::thread producer([&ring] { ASSERT_EQ(ring.push(1), ouroboros::status::k_ok); });
    while (ring.writable_count() == 8u)
    {
        std::this_thread::yield();
    }
    int early = 0;
    EXPECT_EQ(ring.pop(early), ouroboros::status::k_empty);
    EXPECT_EQ(ring.readable_count(), 0u);
    PauseHook::gate.store(1);
    producer.join();
    ASSERT_EQ(ring.pop(early), ouroboros::status::k_ok);
    EXPECT_EQ(early, 1);
}

struct hold_hook
{
    static std::atomic<int> gate;
    static bool allow_attempt()
    {
        return true;
    }
    static void after_claim()
    {
        int expected = 0;
        if (!gate.compare_exchange_strong(expected, 2, std::memory_order_acq_rel))
        {
            return;
        }
        while (gate.load(std::memory_order_acquire) == 2)
        {
            std::this_thread::yield();
        }
    }
    static void before_publish() {}
};

std::atomic<int> hold_hook::gate{0};

TEST(SpmcQueue, PreemptedConsumerDoesNotDuplicateTheSlot)
{
    ouroboros::spmc_inline<int, 8, ouroboros::atomic_concurrent, ouroboros::isolated_layout,
                           hold_hook>
        ring;
    ASSERT_EQ(ring.push(1), ouroboros::status::k_ok);
    ASSERT_EQ(ring.push(2), ouroboros::status::k_ok);
    hold_hook::gate.store(0);
    int first = 0;
    std::thread consumer([&ring, &first] { ASSERT_EQ(ring.pop(first), ouroboros::status::k_ok); });
    while (hold_hook::gate.load(std::memory_order_acquire) != 2)
    {
        std::this_thread::yield();
    }
    int second = 0;
    ASSERT_EQ(ring.pop(second), ouroboros::status::k_ok);
    EXPECT_EQ(second, 2);
    hold_hook::gate.store(1);
    consumer.join();
    EXPECT_EQ(first, 1);
    EXPECT_EQ(ring.pop(second), ouroboros::status::k_empty);
}

TEST(History, PinnedSamplesStayStableWhileWriterIsBlocked)
{
    ouroboros::circular_history<int, 4> history;
    for (int value = 1; value <= 4; ++value)
    {
        ASSERT_EQ(history.write(value), ouroboros::status::k_ok);
    }
    ouroboros::circular_history<int, 4>::snapshot snapshot;
    ASSERT_EQ(history.pin(&snapshot), ouroboros::status::k_ok);
    const int owned = snapshot.spans().first.data[0];
    std::thread writer(
        [&history]
        {
            for (int value = 10; value < 20; ++value)
            {
                const ouroboros::status result = history.write(value);
                if (result != ouroboros::status::k_ok &&
                    result != ouroboros::status::k_device_owned)
                {
                    FAIL();
                }
            }
        });
    writer.join();
    EXPECT_EQ(snapshot.spans().first.data[0], owned);
    EXPECT_EQ(history.write(30), ouroboros::status::k_device_owned);
    ASSERT_EQ(snapshot.release(), ouroboros::status::k_ok);
}

TEST(Version, ReportsTwoZeroZero)
{
    EXPECT_EQ(ouroboros::version::k_major, 2);
    EXPECT_EQ(ouroboros::version::k_minor, 0);
    EXPECT_EQ(ouroboros::version::k_patch, 0);
    EXPECT_EQ(ouroboros::version::k_packed, 0x020000u);
}

TEST(SpmcQueue, CapacityOneDoesNotOverwriteOrSpin)
{
    ouroboros::spmc_inline<int, 1> ring;
    ASSERT_EQ(ring.push(5), ouroboros::status::k_ok);
    EXPECT_EQ(ring.push(6), ouroboros::status::k_full);
    int out = 0;
    ASSERT_EQ(ring.pop(out), ouroboros::status::k_ok);
    EXPECT_EQ(out, 5);
    EXPECT_EQ(ring.pop(out), ouroboros::status::k_empty);
}

TEST(History, PinBlocksOverwriteAndCopyIsChronological)
{
    ouroboros::circular_history<int, 4> history;
    for (int value = 1; value <= 4; ++value)
    {
        ASSERT_EQ(history.write(value), ouroboros::status::k_ok);
    }
    ouroboros::circular_history<int, 4>::snapshot snapshot;
    ASSERT_EQ(history.pin(&snapshot), ouroboros::status::k_ok);
    EXPECT_EQ(history.write(5), ouroboros::status::k_device_owned);
    int copied[4] = {};
    std::uint32_t count = 0;
    ASSERT_EQ(history.copy_chronological(copied, 4, &count), ouroboros::status::k_ok);
    EXPECT_EQ(count, 4u);
    EXPECT_EQ(copied[0], 1);
    EXPECT_EQ(copied[3], 4);
    ASSERT_EQ(snapshot.release(), ouroboros::status::k_ok);
    ASSERT_EQ(history.write(5), ouroboros::status::k_ok);
    ASSERT_EQ(history.copy_chronological(copied, 4, &count), ouroboros::status::k_ok);
    EXPECT_EQ(copied[0], 2);
    EXPECT_EQ(copied[3], 5);
}

TEST(Layout, CompactControlIsSmallerThanIsolated)
{
    constexpr std::size_t compact =
        ouroboros::spsc_inline<std::uint8_t, 16, ouroboros::single_context,
                               ouroboros::compact_layout>::control_bytes();
    constexpr std::size_t isolated =
        ouroboros::spsc_inline<std::uint8_t, 16, ouroboros::atomic_concurrent,
                               ouroboros::isolated_layout>::control_bytes();
    EXPECT_LT(compact, isolated);
    EXPECT_LT(compact, 64u);
}

} // namespace
