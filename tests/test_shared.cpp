// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "ouroboros/cache_maintenance.hpp"
#include "ouroboros/spsc_queue.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <vector>

#if defined(__linux__)
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace
{

std::uint32_t g_mask_depth = 0;

void enter_mask()
{
    ++g_mask_depth;
}

void leave_mask()
{
    --g_mask_depth;
}

TEST(SyncPolicy, InterruptMaskIsNotMulticoreAndBalances)
{
    ouroboros::spsc_inline<int, 4, ouroboros::irq_mask<enter_mask, leave_mask>,
                           ouroboros::compact_layout>
        ring;
    EXPECT_FALSE(ring.k_multicore);
    EXPECT_TRUE(ring.k_irq_safe);
    ASSERT_EQ(ring.push(7), ouroboros::status::k_ok);
    int value = 0;
    ASSERT_EQ(ring.pop(value), ouroboros::status::k_ok);
    EXPECT_EQ(value, 7);
    EXPECT_EQ(g_mask_depth, 0u);
}

TEST(SyncPolicy, SingleContextIsNotIrqSafe)
{
    ouroboros::spsc_inline<int, 4, ouroboros::single_context, ouroboros::compact_layout> ring;
    EXPECT_FALSE(decltype(ring)::k_multicore);
    EXPECT_FALSE(decltype(ring)::k_irq_safe);
    ASSERT_EQ(ring.push(3), ouroboros::status::k_ok);
    int value = 0;
    ASSERT_EQ(ring.pop(value), ouroboros::status::k_ok);
    EXPECT_EQ(value, 3);
}

struct clean_log
{
    std::uintptr_t address;
    std::size_t length;
    bool invalidate;
};

void record_clean(void* address, std::size_t length, void* context)
{
    auto* log = static_cast<std::vector<clean_log>*>(context);
    log->push_back(clean_log{reinterpret_cast<std::uintptr_t>(address), length, false});
}

void record_invalidate(void* address, std::size_t length, void* context)
{
    auto* log = static_cast<std::vector<clean_log>*>(context);
    log->push_back(clean_log{reinterpret_cast<std::uintptr_t>(address), length, true});
}

TEST(CacheMaintenance, CleanRoundsOutAndInvalidateRejectsPartialLines)
{
    alignas(32) std::uint8_t buffer[64];
    std::vector<clean_log> log;
    ouroboros::cache_ops ops{record_clean, record_invalidate, &log, 32};
    ouroboros::element_span<std::uint8_t> aligned{buffer, 32};
    EXPECT_EQ(ouroboros::clean_for_device_read(aligned, ops), ouroboros::status::k_ok);
    ASSERT_EQ(log.size(), 1u);
    EXPECT_EQ(log[0].length, 32u);

    ouroboros::element_span<std::uint8_t> partial{buffer + 1, 32};
    EXPECT_EQ(ouroboros::invalidate_for_device_write(partial, ops),
              ouroboros::status::k_invalid_operation);
    EXPECT_EQ(log.size(), 1u);
    EXPECT_EQ(ouroboros::invalidate_for_device_write(aligned, ops), ouroboros::status::k_ok);
    EXPECT_TRUE(log.back().invalidate);
}

#if defined(__linux__)

TEST(SharedMemory, DistinctMappingsExchangeOneRecord)
{
    using view = ouroboros::spsc_view<std::uint32_t>;
    const std::size_t bytes = view::bytes_required(32);
    const int fd = memfd_create("ouroboros", 0);
    ASSERT_GE(fd, 0);
    ASSERT_EQ(ftruncate(fd, static_cast<off_t>(bytes)), 0);
    void* first = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    void* second = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    ASSERT_NE(first, MAP_FAILED);
    ASSERT_NE(second, MAP_FAILED);
    ASSERT_NE(first, second);

    view writer;
    ASSERT_EQ(view::init(first, bytes, 32, &writer), ouroboros::status::k_ok);
    view reader;
    ASSERT_EQ(view::attach(second, bytes, &reader), ouroboros::status::k_ok);
    ASSERT_EQ(writer.push(0xA5A5A5A5u), ouroboros::status::k_ok);
    std::uint32_t value = 0;
    ASSERT_EQ(reader.pop(value), ouroboros::status::k_ok);
    EXPECT_EQ(value, 0xA5A5A5A5u);

    const pid_t child = fork();
    ASSERT_GE(child, 0);
    if (child == 0)
    {
        void* third = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (third == MAP_FAILED || third == first)
        {
            _exit(2);
        }
        view peer;
        if (view::attach(third, bytes, &peer) != ouroboros::status::k_ok)
        {
            _exit(3);
        }
        std::uint32_t seen = 0;
        if (peer.pop(seen) != ouroboros::status::k_empty)
        {
            _exit(4);
        }
        if (peer.push(0x11223344u) != ouroboros::status::k_ok)
        {
            _exit(5);
        }
        _exit(0);
    }
    int status = 1;
    ASSERT_EQ(waitpid(child, &status, 0), child);
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 0);
    ASSERT_EQ(reader.pop(value), ouroboros::status::k_ok);
    EXPECT_EQ(value, 0x11223344u);

    munmap(first, bytes);
    munmap(second, bytes);
    close(fd);
}

TEST(SharedMemory, SustainedExchangeAcrossTwoAddresses)
{
    using view = ouroboros::spsc_view<std::uint32_t>;
    const std::size_t bytes = view::bytes_required(64);
    const int fd = memfd_create("ouroboros-sustained", 0);
    ASSERT_GE(fd, 0);
    ASSERT_EQ(ftruncate(fd, static_cast<off_t>(bytes)), 0);
    void* first = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    void* second = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    ASSERT_NE(first, MAP_FAILED);
    ASSERT_NE(second, MAP_FAILED);
    ASSERT_NE(first, second);
    view writer;
    view reader;
    ASSERT_EQ(view::init(first, bytes, 64, &writer), ouroboros::status::k_ok);
    ASSERT_EQ(view::attach(second, bytes, &reader), ouroboros::status::k_ok);
    constexpr std::uint32_t k_count = 100000;
    std::uint32_t produced = 0;
    std::uint32_t consumed = 0;
    while (consumed < k_count)
    {
        if (produced < k_count && writer.push(produced) == ouroboros::status::k_ok)
        {
            ++produced;
        }
        std::uint32_t value = 0;
        if (reader.pop(value) == ouroboros::status::k_ok)
        {
            ASSERT_EQ(value, consumed);
            ++consumed;
        }
    }
    EXPECT_EQ(produced, k_count);
    EXPECT_EQ(consumed, k_count);
    munmap(first, bytes);
    munmap(second, bytes);
    close(fd);
}

#endif

} // namespace
