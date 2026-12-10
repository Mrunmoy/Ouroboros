// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#pragma once

/// @file mpsc_queue.hpp
/// @brief Multiple-producer, single-consumer queue.
///
/// Push and pop only. There is no zero-copy reservation: a producer that is
/// preempted after claiming a slot and before publishing it must not be
/// overtaken, or FIFO order would break. That blocked prefix means the
/// algorithm is not lock-free and not wait-free, even when the 32-bit atomic
/// used for the claim is lock-free.
///
/// Retries stop at SyncPolicy::k_max_retries and return k_contention.
/// k_full means the slot for this cursor is still occupied. reset() and
/// rebase_if_idle() require every producer and the consumer to be outside
/// the queue.

#include "ouroboros/detail/cursor.hpp"
#include "ouroboros/layout.hpp"
#include "ouroboros/status.hpp"
#include "ouroboros/sync_policy.hpp"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace ouroboros
{

/// @brief Default MPSC/SPMC instrumentation. Empty hooks are inlined away.
struct contention_hook
{
    static bool allow_attempt()
    {
        return true;
    }

    static void after_claim() {}

    static void before_publish() {}
};

template <typename Element, std::uint32_t Capacity, typename SyncPolicy = atomic_concurrent,
          typename LayoutPolicy = isolated_layout, typename Hook = contention_hook>
class mpsc_inline
{
    static_assert(Capacity > 0 && (Capacity & (Capacity - 1u)) == 0,
                  "Capacity must be a power of two");
    static_assert(std::is_trivially_copyable_v<Element>, "Element must be trivially copyable");
    static_assert(Capacity <= (std::uint32_t{1} << 31), "Capacity must be at most 2^31");
    static_assert(SyncPolicy::k_max_retries > 0, "k_max_retries must be at least 1");
    static_assert(!SyncPolicy::k_atomic || std::atomic<std::uint32_t>::is_always_lock_free,
                  "atomic_concurrent requires lock-free 32-bit atomics");

    static constexpr std::uint32_t k_mask = Capacity - 1u;
    static constexpr std::uint32_t k_empty = 0;
    static constexpr std::uint32_t k_writing = 1;
    static constexpr std::uint32_t k_ready = 2;
    static constexpr std::uint32_t k_reading = 3;

    struct slot
    {
        detail::cursor<SyncPolicy::k_atomic> m_sequence{};
        Element m_value{};
    };

public:
    using value_type = Element;

    static constexpr bool k_wait_free = false;
    static constexpr bool k_lock_free = false;
    static constexpr bool k_multicore = SyncPolicy::k_multicore;
    static constexpr bool k_irq_safe = SyncPolicy::k_irq_safe;

    mpsc_inline()
    {
        for (std::uint32_t index = 0; index < Capacity; ++index)
        {
            m_slots[index].m_sequence.store(index, std::memory_order_relaxed);
        }
    }

    mpsc_inline(const mpsc_inline&) = delete;
    mpsc_inline& operator=(const mpsc_inline&) = delete;

    [[nodiscard]] static constexpr std::uint32_t capacity()
    {
        return Capacity;
    }

    [[nodiscard]] static constexpr std::size_t storage_bytes()
    {
        return sizeof(mpsc_inline);
    }

    [[nodiscard]] static constexpr std::size_t slot_bytes()
    {
        return sizeof(slot);
    }

    [[nodiscard]] status push(const Element& item)
    {
        if constexpr (Capacity == 1)
        {
            return push_one(item);
        }
        return push_many(item);
    }

    [[nodiscard]] status pop(Element& item)
    {
        if constexpr (Capacity == 1)
        {
            return pop_one(item);
        }
        return pop_many(item);
    }

    /// @brief Published prefix. Claimed but unpublished slots are not included.
    [[nodiscard]] std::uint32_t readable_count() const
    {
        if constexpr (Capacity == 1)
        {
            return m_slots[0].m_sequence.load(std::memory_order_acquire) == k_ready ? 1u : 0u;
        }
        const std::uint32_t tail = m_tail.m_value.load(std::memory_order_relaxed);
        const std::uint32_t head = m_head.m_value.load(std::memory_order_acquire);
        const std::uint32_t claimed = head - tail;
        const std::uint32_t limit = claimed < Capacity ? claimed : Capacity;
        std::uint32_t count = 0;
        for (std::uint32_t index = 0; index < limit; ++index)
        {
            const std::uint32_t sequence =
                m_slots[(tail + index) & k_mask].m_sequence.load(std::memory_order_acquire);
            if (sequence != tail + index + 1u)
            {
                break;
            }
            ++count;
        }
        return count;
    }

    [[nodiscard]] std::uint32_t writable_count() const
    {
        if constexpr (Capacity == 1)
        {
            return m_slots[0].m_sequence.load(std::memory_order_acquire) == k_empty ? 1u : 0u;
        }
        policy_section<SyncPolicy> section;
        const std::uint32_t head = m_head.m_value.load(std::memory_order_relaxed);
        const std::uint32_t tail = m_tail.m_value.load(std::memory_order_acquire);
        return Capacity - (head - tail);
    }

    [[nodiscard]] status reset()
    {
        policy_section<SyncPolicy> section;
        m_head.m_value.store(0, std::memory_order_relaxed);
        m_tail.m_value.store(0, std::memory_order_relaxed);
        for (std::uint32_t index = 0; index < Capacity; ++index)
        {
            m_slots[index].m_sequence.store(index, std::memory_order_relaxed);
        }
        return status::k_ok;
    }

    [[nodiscard]] status rebase_if_idle(std::uint32_t cursor)
    {
        if (readable_count() != 0 || writable_count() != Capacity)
        {
            return status::k_invalid_operation;
        }
        if constexpr (Capacity > 1)
        {
            for (std::uint32_t index = 0; index < Capacity; ++index)
            {
                m_slots[(cursor + index) & k_mask].m_sequence.store(cursor + index,
                                                                    std::memory_order_relaxed);
            }
        }
        m_head.m_value.store(cursor, std::memory_order_relaxed);
        m_tail.m_value.store(cursor, std::memory_order_relaxed);
        return status::k_ok;
    }

private:
    struct alignas(LayoutPolicy::k_isolate ? LayoutPolicy::k_cache_line : 4) cursor_line
    {
        detail::cursor<SyncPolicy::k_atomic> m_value{};
    };

    [[nodiscard]] status push_one(const Element& item)
    {
        for (std::uint32_t attempt = 0; attempt < SyncPolicy::k_max_retries; ++attempt)
        {
            if (!Hook::allow_attempt())
            {
                continue;
            }
            std::uint32_t sequence = m_slots[0].m_sequence.load(std::memory_order_acquire);
            if (sequence != k_empty)
            {
                return status::k_full;
            }
            if (!compare_exchange(m_slots[0].m_sequence, &sequence, k_writing))
            {
                continue;
            }
            Hook::after_claim();
            std::memcpy(&m_slots[0].m_value, &item, sizeof(Element));
            Hook::before_publish();
            m_head.m_value.store(m_head.m_value.load(std::memory_order_relaxed) + 1u,
                                 std::memory_order_release);
            m_slots[0].m_sequence.store(k_ready, std::memory_order_release);
            return status::k_ok;
        }
        return status::k_contention;
    }

    [[nodiscard]] status pop_one(Element& item)
    {
        std::uint32_t sequence = k_ready;
        if (!compare_exchange(m_slots[0].m_sequence, &sequence, k_reading))
        {
            return status::k_empty;
        }
        std::memcpy(&item, &m_slots[0].m_value, sizeof(Element));
        m_slots[0].m_sequence.store(k_empty, std::memory_order_release);
        m_tail.m_value.store(m_tail.m_value.load(std::memory_order_relaxed) + 1u,
                             std::memory_order_release);
        return status::k_ok;
    }

    [[nodiscard]] status push_many(const Element& item)
    {
        std::uint32_t position = m_head.m_value.load(std::memory_order_relaxed);
        for (std::uint32_t attempt = 0; attempt < SyncPolicy::k_max_retries; ++attempt)
        {
            if (!Hook::allow_attempt())
            {
                continue;
            }
            slot& chosen = m_slots[position & k_mask];
            const std::uint32_t sequence = chosen.m_sequence.load(std::memory_order_acquire);
            if (sequence == position)
            {
                if (!compare_exchange(m_head.m_value, &position, position + 1u))
                {
                    continue;
                }
                Hook::after_claim();
                std::memcpy(&chosen.m_value, &item, sizeof(Element));
                Hook::before_publish();
                chosen.m_sequence.store(position + 1u, std::memory_order_release);
                return status::k_ok;
            }
            if (detail::relate_cursor(position, sequence, Capacity) ==
                detail::cursor_relation::k_behind)
            {
                return status::k_full;
            }
            position = m_head.m_value.load(std::memory_order_relaxed);
        }
        return status::k_contention;
    }

    [[nodiscard]] status pop_many(Element& item)
    {
        const std::uint32_t position = m_tail.m_value.load(std::memory_order_relaxed);
        slot& chosen = m_slots[position & k_mask];
        const std::uint32_t sequence = chosen.m_sequence.load(std::memory_order_acquire);
        if (sequence != position + 1u)
        {
            return status::k_empty;
        }
        std::memcpy(&item, &chosen.m_value, sizeof(Element));
        chosen.m_sequence.store(position + Capacity, std::memory_order_release);
        m_tail.m_value.store(position + 1u, std::memory_order_release);
        return status::k_ok;
    }

    template <bool Atomic>
    [[nodiscard]] static bool compare_exchange(detail::cursor<Atomic>& cursor,
                                               std::uint32_t* expected, std::uint32_t desired)
    {
        if constexpr (Atomic)
        {
            return cursor.m_value.compare_exchange_weak(
                *expected, desired, std::memory_order_acq_rel, std::memory_order_relaxed);
        }
        else
        {
            if (cursor.m_value != *expected)
            {
                *expected = cursor.m_value;
                return false;
            }
            cursor.m_value = desired;
            return true;
        }
    }

    cursor_line m_head{};
    cursor_line m_tail{};
    slot m_slots[Capacity];
};

} // namespace ouroboros
