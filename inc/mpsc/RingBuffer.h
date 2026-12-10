// MIT License - see LICENSE file for details.
//
// Multiple-producer, single-consumer ring.
//
// Producers claim a slot with a bounded compare-and-swap on the head cursor,
// copy the payload, then publish the slot. The single consumer copies a
// published slot and only then recycles it.
//
// Capacity 1 cannot use the lap encoding below: publishing pos + 1 and
// recycling pos + Capacity write the same sequence, so a second producer
// overwrites a slot the consumer still owns. Capacity 1 uses an explicit
// empty / writing / ready / reading state in the same sequence word.
//
// A producer preempted after a successful claim and before publication
// blocks every later slot. That is required to keep FIFO order, and it
// means the algorithm is not lock-free as a whole. Lock-free uint32_t
// atomics do not change that. Retries are bounded by MaxRetries; exhaustion
// returns false so the caller can back off. false also means the ring is full.
//
// readAvailable() counts a published prefix. It does not treat a claimed but
// unpublished slot as readable. writeAvailable() counts unclaimed slots.
// Both are approximate under concurrency. reset() and rebaseIfEmpty() require
// every producer and the consumer to be outside push() and pop().

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace ouroboros::mpsc
{

template <typename T>
struct Slot
{
    std::atomic<uint32_t> sequence;
    T data;
};

template <typename T, uint32_t Capacity, uint32_t CacheLineSize = 64, uint32_t MaxRetries = 1024>
class RingBuffer
{
    static_assert(Capacity > 0 && (Capacity & (Capacity - 1)) == 0,
                  "RingBuffer capacity must be a power of 2");
    static_assert(std::is_trivially_copyable_v<T>,
                  "RingBuffer element type must be trivially copyable");
    static_assert(CacheLineSize > sizeof(std::atomic<uint32_t>),
                  "CacheLineSize must be greater than sizeof(atomic<uint32_t>)");
    static_assert(CacheLineSize > 0 && (CacheLineSize & (CacheLineSize - 1)) == 0,
                  "CacheLineSize must be a power of 2");
    static_assert(Capacity <= (uint32_t{1} << 31),
                  "Capacity must be at most 2^31 so occupancy fits in a uint32_t distance");
    static_assert(std::atomic<uint32_t>::is_always_lock_free,
                  "The legacy MPSC ring requires lock-free uint32_t atomics. "
                  "Use ouroboros::mpsc_inline with an interrupt-masking policy on Cortex-M0.");
    static_assert(MaxRetries > 0, "MaxRetries must be at least 1");

    static constexpr uint32_t Mask = Capacity - 1;
    static constexpr uint32_t kEmpty = 0;
    static constexpr uint32_t kWriting = 1;
    static constexpr uint32_t kReady = 2;
    static constexpr uint32_t kReading = 3;

public:
    using value_type = T;

    // Not wait-free. Not lock-free while a claim can block publication.
    static constexpr bool waitFree = false;
    static constexpr bool lockFree = false;

    struct alignas(CacheLineSize) ControlBlock
    {
        std::atomic<uint32_t> head{0};
        char pad1[CacheLineSize - sizeof(std::atomic<uint32_t>)];
        std::atomic<uint32_t> tail{0};
        char pad2[CacheLineSize - sizeof(std::atomic<uint32_t>)];
    };

    RingBuffer()
    {
        for (uint32_t index = 0; index < Capacity; ++index)
        {
            m_slots[index].sequence.store(index, std::memory_order_relaxed);
        }
    }

    RingBuffer(const RingBuffer&) = delete;
    RingBuffer& operator=(const RingBuffer&) = delete;
    RingBuffer(RingBuffer&&) = delete;
    RingBuffer& operator=(RingBuffer&&) = delete;

    [[nodiscard]] bool push(const T& item)
    {
        if constexpr (Capacity == 1)
        {
            return push_one(item);
        }
        return push_many(item);
    }

    [[nodiscard]] bool pop(T& item)
    {
        if constexpr (Capacity == 1)
        {
            return pop_one(item);
        }
        return pop_many(item);
    }

    [[nodiscard]] uint32_t readAvailable() const
    {
        if constexpr (Capacity == 1)
        {
            const uint32_t sequence = m_slots[0].sequence.load(std::memory_order_acquire);
            return sequence == kReady ? 1u : 0u;
        }

        const uint32_t tail = m_ctrl.tail.load(std::memory_order_relaxed);
        const uint32_t head = m_ctrl.head.load(std::memory_order_acquire);
        const uint32_t claimed = head - tail;
        const uint32_t limit = claimed < Capacity ? claimed : Capacity;
        uint32_t count = 0;
        for (uint32_t index = 0; index < limit; ++index)
        {
            const uint32_t sequence =
                m_slots[(tail + index) & Mask].sequence.load(std::memory_order_acquire);
            if (sequence != tail + index + 1)
            {
                break;
            }
            ++count;
        }
        return count;
    }

    [[nodiscard]] uint32_t writeAvailable() const
    {
        if constexpr (Capacity == 1)
        {
            const uint32_t sequence = m_slots[0].sequence.load(std::memory_order_acquire);
            return sequence == kEmpty ? 1u : 0u;
        }

        const uint32_t head = m_ctrl.head.load(std::memory_order_relaxed);
        const uint32_t tail = m_ctrl.tail.load(std::memory_order_acquire);
        return Capacity - (head - tail);
    }

    [[nodiscard]] bool isEmpty() const
    {
        return readAvailable() == 0;
    }

    [[nodiscard]] bool isFull() const
    {
        return writeAvailable() == 0;
    }

    static constexpr uint32_t capacity()
    {
        return Capacity;
    }

    static constexpr uint32_t cacheLineSize()
    {
        return CacheLineSize;
    }

    static constexpr uint32_t maxRetries()
    {
        return MaxRetries;
    }

    // Requires every producer and the consumer to be outside push() and pop().
    void reset()
    {
        m_ctrl.head.store(0, std::memory_order_relaxed);
        m_ctrl.tail.store(0, std::memory_order_relaxed);
        for (uint32_t index = 0; index < Capacity; ++index)
        {
            m_slots[index].sequence.store(index, std::memory_order_relaxed);
        }
    }

    // Moves the cursors of an empty ring. Used to exercise uint32 wrap and to
    // recover alignment. Fails when a slot is still occupied.
    [[nodiscard]] bool rebaseIfEmpty(uint32_t cursor)
    {
        if constexpr (Capacity == 1)
        {
            const uint32_t sequence = m_slots[0].sequence.load(std::memory_order_relaxed);
            if (sequence != kEmpty)
            {
                return false;
            }
        }
        else if (readAvailable() != 0 || writeAvailable() != Capacity)
        {
            return false;
        }

        if constexpr (Capacity > 1)
        {
            for (uint32_t index = 0; index < Capacity; ++index)
            {
                m_slots[(cursor + index) & Mask].sequence.store(cursor + index,
                                                                std::memory_order_relaxed);
            }
        }
        m_ctrl.head.store(cursor, std::memory_order_relaxed);
        m_ctrl.tail.store(cursor, std::memory_order_relaxed);
        return true;
    }

private:
    [[nodiscard]] bool push_one(const T& item)
    {
        for (uint32_t attempt = 0; attempt < MaxRetries; ++attempt)
        {
            uint32_t sequence = m_slots[0].sequence.load(std::memory_order_acquire);
            if (sequence != kEmpty)
            {
                return false;
            }
            if (!m_slots[0].sequence.compare_exchange_weak(
                    sequence, kWriting, std::memory_order_acq_rel, std::memory_order_acquire))
            {
                continue;
            }
            std::memcpy(&m_slots[0].data, &item, sizeof(T));
            m_ctrl.head.fetch_add(1, std::memory_order_release);
            m_slots[0].sequence.store(kReady, std::memory_order_release);
            return true;
        }
        return false;
    }

    [[nodiscard]] bool pop_one(T& item)
    {
        uint32_t sequence = kReady;
        if (!m_slots[0].sequence.compare_exchange_strong(
                sequence, kReading, std::memory_order_acq_rel, std::memory_order_acquire))
        {
            return false;
        }
        std::memcpy(&item, &m_slots[0].data, sizeof(T));
        m_slots[0].sequence.store(kEmpty, std::memory_order_release);
        m_ctrl.tail.fetch_add(1, std::memory_order_release);
        return true;
    }

    [[nodiscard]] bool push_many(const T& item)
    {
        uint32_t position = m_ctrl.head.load(std::memory_order_relaxed);
        for (uint32_t attempt = 0; attempt < MaxRetries; ++attempt)
        {
            Slot<T>& slot = m_slots[position & Mask];
            const uint32_t sequence = slot.sequence.load(std::memory_order_acquire);
            if (sequence == position)
            {
                if (m_ctrl.head.compare_exchange_weak(position, position + 1,
                                                      std::memory_order_acq_rel,
                                                      std::memory_order_relaxed))
                {
                    std::memcpy(&slot.data, &item, sizeof(T));
                    slot.sequence.store(position + 1, std::memory_order_release);
                    return true;
                }
                continue;
            }

            // A modular distance of at most one lap means this slot has not
            // been recycled for `position`. Larger distances are a stale
            // cursor; signed comparison would mis-classify those as full
            // once the gap crosses 2^31.
            const uint32_t behind = position - sequence;
            if (behind > 0 && behind <= Capacity)
            {
                return false;
            }
            position = m_ctrl.head.load(std::memory_order_relaxed);
        }
        return false;
    }

    [[nodiscard]] bool pop_many(T& item)
    {
        const uint32_t position = m_ctrl.tail.load(std::memory_order_relaxed);
        Slot<T>& slot = m_slots[position & Mask];
        const uint32_t sequence = slot.sequence.load(std::memory_order_acquire);
        if (sequence != position + 1)
        {
            return false;
        }
        std::memcpy(&item, &slot.data, sizeof(T));
        slot.sequence.store(position + Capacity, std::memory_order_release);
        m_ctrl.tail.store(position + 1, std::memory_order_release);
        return true;
    }

    ControlBlock m_ctrl;
    Slot<T> m_slots[Capacity];
};

} // namespace ouroboros::mpsc
