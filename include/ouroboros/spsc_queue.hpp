// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#pragma once

/// @file spsc_queue.hpp
/// @brief Single-producer, single-consumer queue with copying and zero-copy access.
///
/// One producer execution context and one consumer execution context. A second
/// producer, a second consumer, or a re-entrant call on the same side is
/// undefined. The sync policy decides how those two contexts synchronise.
///
/// Outstanding reservations: one write reservation and one read reservation.
/// Producer lifecycle is reserve, fill, then commit or cancel. Consumer
/// lifecycle is acquire, process, then release or cancel. Unpublished bytes
/// are not readable. Unreleased bytes are not reusable.
///
/// cancel() on a software reservation returns uncommitted or unreleased
/// storage to the ring. cancel() after mark_external() returns k_device_owned
/// and leaves the storage pinned. complete_after_quiesce() is the only
/// completion path once a device owns the reservation; the caller certifies
/// that the device is idle. Destroying an externally owned reservation latches
/// k_device_owned and keeps the storage pinned until recover_producer() or
/// recover_consumer().
///
/// Copying write/read and reservation operations do not retry. With
/// single_context or atomic_concurrent they are wait-free. An irq_mask policy
/// is wait-free only to the extent its enter/leave functions are. irq_mask is
/// single-core mutual exclusion, not multicore synchronisation.
///
/// reset() and rebase_if_idle() require both contexts to be outside the queue
/// and require that no reservation is outstanding. The shared region contains
/// no pointers. Interprocess publication of the header is the release store of
/// the magic word; the peer must acquire-load that word. Portable C++ does not
/// promise interprocess atomic visibility. The mapping must be coherent and
/// the atomic policy must compile to hardware atomics rather than a private lock.

#include "ouroboros/detail/cursor.hpp"
#include "ouroboros/detail/region.hpp"
#include "ouroboros/layout.hpp"
#include "ouroboros/status.hpp"
#include "ouroboros/sync_policy.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <new>
#include <type_traits>

namespace ouroboros
{

inline constexpr std::uint32_t k_spsc_magic = 0x4F55524Fu;
inline constexpr std::uint32_t k_spsc_layout_version = 1;
inline constexpr std::uint32_t k_owner_none = 0;
inline constexpr std::uint32_t k_owner_software = 1;
inline constexpr std::uint32_t k_owner_external = 2;

template <typename SyncPolicy, typename LayoutPolicy>
struct alignas(LayoutPolicy::k_isolate ? LayoutPolicy::k_cache_line : 4) spsc_producer_state
{
    detail::cursor<SyncPolicy::k_atomic> m_published{};
    detail::cursor<SyncPolicy::k_atomic> m_reserved{};
    detail::cursor<SyncPolicy::k_atomic> m_ticket{};
    detail::cursor<SyncPolicy::k_atomic> m_owner{};
};

template <typename SyncPolicy, typename LayoutPolicy>
struct alignas(LayoutPolicy::k_isolate ? LayoutPolicy::k_cache_line : 4) spsc_consumer_state
{
    detail::cursor<SyncPolicy::k_atomic> m_released{};
    detail::cursor<SyncPolicy::k_atomic> m_acquired{};
    detail::cursor<SyncPolicy::k_atomic> m_ticket{};
    detail::cursor<SyncPolicy::k_atomic> m_owner{};
};

/// @brief Pointer-free SPSC header. Payload begins at m_data_offset.
template <typename SyncPolicy, typename LayoutPolicy>
struct spsc_control
{
    std::uint32_t m_magic{0};
    std::uint32_t m_layout_version{0};
    std::uint32_t m_capacity{0};
    std::uint32_t m_element_size{0};
    std::uint32_t m_element_align{0};
    std::uint32_t m_data_offset{0};
    std::uint32_t m_fault{0};
    spsc_producer_state<SyncPolicy, LayoutPolicy> m_producer{};
    spsc_consumer_state<SyncPolicy, LayoutPolicy> m_consumer{};
};

template <typename Element, typename SyncPolicy, typename LayoutPolicy>
class spsc_write_reservation
{
public:
    spsc_write_reservation() = default;
    spsc_write_reservation(const spsc_write_reservation&) = delete;
    spsc_write_reservation& operator=(const spsc_write_reservation&) = delete;

    spsc_write_reservation(spsc_write_reservation&& other) noexcept
    {
        move_from(other);
    }

    spsc_write_reservation& operator=(spsc_write_reservation&& other) noexcept
    {
        if (this != &other)
        {
            abandon();
            move_from(other);
        }
        return *this;
    }

    ~spsc_write_reservation()
    {
        abandon();
    }

    [[nodiscard]] bool active() const
    {
        return m_active;
    }

    [[nodiscard]] std::uint32_t count() const
    {
        return m_active ? (m_count - m_committed) : 0u;
    }

    [[nodiscard]] element_region<Element> spans() const
    {
        if (!m_active)
        {
            return {};
        }
        return detail::region_at(m_data, m_capacity, m_start + m_committed, m_count - m_committed);
    }

    /// @brief Publish the next count reserved elements. A short commit leaves the
    ///        remainder reserved.
    [[nodiscard]] status commit(std::uint32_t count)
    {
        if (!live())
        {
            return status::k_invalid_reservation;
        }
        if (external_owner())
        {
            return status::k_device_owned;
        }
        if (count > m_count - m_committed)
        {
            return status::k_invalid_operation;
        }
        publish(count, false);
        return status::k_ok;
    }

    /// @brief Drop a software reservation. Committed elements stay published.
    [[nodiscard]] status cancel()
    {
        if (!live())
        {
            return status::k_invalid_reservation;
        }
        if (external_owner())
        {
            return status::k_device_owned;
        }
        rewind();
        m_active = false;
        return status::k_ok;
    }

    /// @brief Record that a device now reads or writes this reservation.
    [[nodiscard]] status mark_external()
    {
        if (!live())
        {
            return status::k_invalid_reservation;
        }
        policy_section<SyncPolicy> section;
        m_control->m_producer.m_owner.store(k_owner_external, std::memory_order_relaxed);
        m_external = true;
        return status::k_ok;
    }

    /// @brief Publish count elements and drop the rest after the device is idle.
    [[nodiscard]] status complete_after_quiesce(std::uint32_t count)
    {
        if (!live())
        {
            return status::k_invalid_reservation;
        }
        if (count > m_count - m_committed)
        {
            return status::k_invalid_operation;
        }
        publish(count, true);
        return status::k_ok;
    }

private:
    template <typename, typename, typename>
    friend class spsc_ops;

    using control_type = spsc_control<SyncPolicy, LayoutPolicy>;

    [[nodiscard]] bool live() const
    {
        return m_active && m_control != nullptr &&
               m_control->m_producer.m_ticket.load(std::memory_order_relaxed) == m_ticket;
    }

    [[nodiscard]] bool external_owner() const
    {
        return m_external ||
               m_control->m_producer.m_owner.load(std::memory_order_relaxed) == k_owner_external;
    }

    void publish(std::uint32_t count, bool close_remainder)
    {
        std::atomic_signal_fence(std::memory_order_release);
        policy_section<SyncPolicy> section;
        const std::uint32_t published = m_start + m_committed + count;
        m_control->m_producer.m_published.store(published, std::memory_order_release);
        m_committed += count;
        if (close_remainder || m_committed == m_count)
        {
            m_control->m_producer.m_reserved.store(published, std::memory_order_relaxed);
            m_control->m_producer.m_owner.store(k_owner_none, std::memory_order_relaxed);
            m_control->m_producer.m_ticket.store(0, std::memory_order_relaxed);
            m_active = false;
        }
    }

    void rewind()
    {
        policy_section<SyncPolicy> section;
        const std::uint32_t published = m_start + m_committed;
        m_control->m_producer.m_reserved.store(published, std::memory_order_relaxed);
        m_control->m_producer.m_owner.store(k_owner_none, std::memory_order_relaxed);
        m_control->m_producer.m_ticket.store(0, std::memory_order_relaxed);
    }

    void abandon()
    {
        if (!m_active || m_control == nullptr)
        {
            return;
        }
        if (external_owner())
        {
            m_control->m_fault = static_cast<std::uint32_t>(status::k_device_owned);
            m_active = false;
            return;
        }
        const status result = cancel();
        if (result != status::k_ok)
        {
            m_control->m_fault = static_cast<std::uint32_t>(result);
        }
    }

    void move_from(spsc_write_reservation& other) noexcept
    {
        m_control = other.m_control;
        m_data = other.m_data;
        m_capacity = other.m_capacity;
        m_ticket = other.m_ticket;
        m_start = other.m_start;
        m_count = other.m_count;
        m_committed = other.m_committed;
        m_external = other.m_external;
        m_active = other.m_active;
        other.m_active = false;
        other.m_control = nullptr;
    }

    control_type* m_control{nullptr};
    Element* m_data{nullptr};
    std::uint32_t m_capacity{0};
    std::uint32_t m_ticket{0};
    std::uint32_t m_start{0};
    std::uint32_t m_count{0};
    std::uint32_t m_committed{0};
    bool m_external{false};
    bool m_active{false};
};

template <typename Element, typename SyncPolicy, typename LayoutPolicy>
class spsc_read_reservation
{
public:
    spsc_read_reservation() = default;
    spsc_read_reservation(const spsc_read_reservation&) = delete;
    spsc_read_reservation& operator=(const spsc_read_reservation&) = delete;

    spsc_read_reservation(spsc_read_reservation&& other) noexcept
    {
        move_from(other);
    }

    spsc_read_reservation& operator=(spsc_read_reservation&& other) noexcept
    {
        if (this != &other)
        {
            abandon();
            move_from(other);
        }
        return *this;
    }

    ~spsc_read_reservation()
    {
        abandon();
    }

    [[nodiscard]] bool active() const
    {
        return m_active;
    }

    [[nodiscard]] std::uint32_t count() const
    {
        return m_active ? (m_count - m_released) : 0u;
    }

    [[nodiscard]] element_region<Element> spans() const
    {
        if (!m_active)
        {
            return {};
        }
        return detail::region_at(m_data, m_capacity, m_start + m_released, m_count - m_released);
    }

    /// @brief Release the next count acquired elements. A short release leaves
    ///        the remainder acquired.
    [[nodiscard]] status release(std::uint32_t count)
    {
        if (!live())
        {
            return status::k_invalid_reservation;
        }
        if (external_owner())
        {
            return status::k_device_owned;
        }
        if (count > m_count - m_released)
        {
            return status::k_invalid_operation;
        }
        finish(count, false);
        return status::k_ok;
    }

    /// @brief Return unreleased elements to the readable side. Nothing is dropped.
    [[nodiscard]] status cancel()
    {
        if (!live())
        {
            return status::k_invalid_reservation;
        }
        if (external_owner())
        {
            return status::k_device_owned;
        }
        rewind();
        m_active = false;
        return status::k_ok;
    }

    [[nodiscard]] status mark_external()
    {
        if (!live())
        {
            return status::k_invalid_reservation;
        }
        policy_section<SyncPolicy> section;
        m_control->m_consumer.m_owner.store(k_owner_external, std::memory_order_relaxed);
        m_external = true;
        return status::k_ok;
    }

    /// @brief Release count elements after the device is idle. The tail becomes
    ///        readable again.
    [[nodiscard]] status complete_after_quiesce(std::uint32_t count)
    {
        if (!live())
        {
            return status::k_invalid_reservation;
        }
        if (count > m_count - m_released)
        {
            return status::k_invalid_operation;
        }
        finish(count, true);
        return status::k_ok;
    }

private:
    template <typename, typename, typename>
    friend class spsc_ops;

    using control_type = spsc_control<SyncPolicy, LayoutPolicy>;

    [[nodiscard]] bool live() const
    {
        return m_active && m_control != nullptr &&
               m_control->m_consumer.m_ticket.load(std::memory_order_relaxed) == m_ticket;
    }

    [[nodiscard]] bool external_owner() const
    {
        return m_external ||
               m_control->m_consumer.m_owner.load(std::memory_order_relaxed) == k_owner_external;
    }

    void finish(std::uint32_t count, bool close_remainder)
    {
        std::atomic_signal_fence(std::memory_order_release);
        policy_section<SyncPolicy> section;
        const std::uint32_t released = m_start + m_released + count;
        m_control->m_consumer.m_released.store(released, std::memory_order_release);
        m_released += count;
        if (close_remainder || m_released == m_count)
        {
            m_control->m_consumer.m_acquired.store(released, std::memory_order_relaxed);
            m_control->m_consumer.m_owner.store(k_owner_none, std::memory_order_relaxed);
            m_control->m_consumer.m_ticket.store(0, std::memory_order_relaxed);
            m_active = false;
        }
    }

    void rewind()
    {
        policy_section<SyncPolicy> section;
        const std::uint32_t released = m_start + m_released;
        m_control->m_consumer.m_acquired.store(released, std::memory_order_relaxed);
        m_control->m_consumer.m_owner.store(k_owner_none, std::memory_order_relaxed);
        m_control->m_consumer.m_ticket.store(0, std::memory_order_relaxed);
    }

    void abandon()
    {
        if (!m_active || m_control == nullptr)
        {
            return;
        }
        if (external_owner())
        {
            m_control->m_fault = static_cast<std::uint32_t>(status::k_device_owned);
            m_active = false;
            return;
        }
        const status result = cancel();
        if (result != status::k_ok)
        {
            m_control->m_fault = static_cast<std::uint32_t>(result);
        }
    }

    void move_from(spsc_read_reservation& other) noexcept
    {
        m_control = other.m_control;
        m_data = other.m_data;
        m_capacity = other.m_capacity;
        m_ticket = other.m_ticket;
        m_start = other.m_start;
        m_count = other.m_count;
        m_released = other.m_released;
        m_external = other.m_external;
        m_active = other.m_active;
        other.m_active = false;
        other.m_control = nullptr;
    }

    control_type* m_control{nullptr};
    Element* m_data{nullptr};
    std::uint32_t m_capacity{0};
    std::uint32_t m_ticket{0};
    std::uint32_t m_start{0};
    std::uint32_t m_count{0};
    std::uint32_t m_released{0};
    bool m_external{false};
    bool m_active{false};
};

template <typename Element, typename SyncPolicy, typename LayoutPolicy>
class spsc_ops
{
public:
    using control_type = spsc_control<SyncPolicy, LayoutPolicy>;
    using write_reservation = spsc_write_reservation<Element, SyncPolicy, LayoutPolicy>;
    using read_reservation = spsc_read_reservation<Element, SyncPolicy, LayoutPolicy>;

    static constexpr bool k_wait_free_copy =
        !SyncPolicy::k_irq_safe || SyncPolicy::k_atomic || !SyncPolicy::k_multicore;

    [[nodiscard]] static std::uint32_t writable_count(control_type* control)
    {
        policy_section<SyncPolicy> section;
        const std::uint32_t reserved =
            control->m_producer.m_reserved.load(std::memory_order_relaxed);
        const std::uint32_t released =
            control->m_consumer.m_released.load(std::memory_order_acquire);
        return control->m_capacity - (reserved - released);
    }

    [[nodiscard]] static std::uint32_t readable_count(control_type* control)
    {
        policy_section<SyncPolicy> section;
        const std::uint32_t published =
            control->m_producer.m_published.load(std::memory_order_acquire);
        const std::uint32_t acquired =
            control->m_consumer.m_acquired.load(std::memory_order_relaxed);
        return published - acquired;
    }

    [[nodiscard]] static status write(control_type* control, Element* data, const Element* source,
                                      std::uint32_t count)
    {
        if (count == 0)
        {
            return status::k_ok;
        }
        if (source == nullptr || data == nullptr)
        {
            return status::k_invalid_operation;
        }
        std::uint32_t start = 0;
        const status claimed = claim_write(control, count, &start, false);
        if (claimed != status::k_ok)
        {
            return claimed;
        }
        detail::copy_into(detail::region_at(data, control->m_capacity, start, count), source,
                          count);
        std::atomic_signal_fence(std::memory_order_release);
        policy_section<SyncPolicy> section;
        control->m_producer.m_published.store(start + count, std::memory_order_release);
        control->m_producer.m_owner.store(k_owner_none, std::memory_order_relaxed);
        control->m_producer.m_ticket.store(0, std::memory_order_relaxed);
        return status::k_ok;
    }

    [[nodiscard]] static status read(control_type* control, Element* data, Element* destination,
                                     std::uint32_t count)
    {
        if (count == 0)
        {
            return status::k_ok;
        }
        if (destination == nullptr || data == nullptr)
        {
            return status::k_invalid_operation;
        }
        std::uint32_t start = 0;
        const status claimed = claim_read(control, count, &start, false);
        if (claimed != status::k_ok)
        {
            return claimed;
        }
        detail::copy_from(destination, detail::region_at(data, control->m_capacity, start, count),
                          count);
        std::atomic_signal_fence(std::memory_order_release);
        policy_section<SyncPolicy> section;
        control->m_consumer.m_released.store(start + count, std::memory_order_release);
        control->m_consumer.m_owner.store(k_owner_none, std::memory_order_relaxed);
        control->m_consumer.m_ticket.store(0, std::memory_order_relaxed);
        return status::k_ok;
    }

    [[nodiscard]] static status reserve_write(control_type* control, Element* data,
                                              std::uint32_t count, bool contiguous, bool partial,
                                              write_reservation* out)
    {
        if (out == nullptr || out->m_active || count == 0)
        {
            return status::k_invalid_operation;
        }
        std::uint32_t taken = count;
        if (contiguous)
        {
            policy_section<SyncPolicy> section;
            const std::uint32_t owner = control->m_producer.m_owner.load(std::memory_order_relaxed);
            if (owner != k_owner_none)
            {
                return owner == k_owner_external ? status::k_device_owned
                                                 : status::k_invalid_operation;
            }
            const std::uint32_t reserved =
                control->m_producer.m_reserved.load(std::memory_order_relaxed);
            const std::uint32_t released =
                control->m_consumer.m_released.load(std::memory_order_acquire);
            const std::uint32_t free_count = control->m_capacity - (reserved - released);
            const std::uint32_t have =
                detail::contiguous_available(reserved, released, control->m_capacity);
            if (free_count == 0 || have == 0)
            {
                return free_count == 0 ? status::k_full : status::k_insufficient_contiguous;
            }
            taken = count;
            if (taken > free_count)
            {
                if (!partial)
                {
                    return status::k_full;
                }
                taken = free_count;
            }
            if (taken > have)
            {
                if (!partial)
                {
                    return status::k_insufficient_contiguous;
                }
                taken = have;
            }
            return open_write(control, data, reserved, taken, out);
        }

        std::uint32_t start = 0;
        const status claimed = claim_write(control, taken, &start, true);
        if (claimed != status::k_ok)
        {
            return claimed;
        }
        open_existing_write(control, data, start, taken, out);
        return status::k_ok;
    }

    [[nodiscard]] static status reserve_read(control_type* control, Element* data,
                                             std::uint32_t count, bool contiguous, bool partial,
                                             read_reservation* out)
    {
        if (out == nullptr || out->m_active || count == 0)
        {
            return status::k_invalid_operation;
        }
        std::uint32_t taken = count;
        if (contiguous)
        {
            policy_section<SyncPolicy> section;
            const std::uint32_t owner = control->m_consumer.m_owner.load(std::memory_order_relaxed);
            if (owner != k_owner_none)
            {
                return owner == k_owner_external ? status::k_device_owned
                                                 : status::k_invalid_operation;
            }
            const std::uint32_t published =
                control->m_producer.m_published.load(std::memory_order_acquire);
            const std::uint32_t acquired =
                control->m_consumer.m_acquired.load(std::memory_order_relaxed);
            const std::uint32_t have_total = published - acquired;
            const std::uint32_t until_end =
                control->m_capacity - (acquired & (control->m_capacity - 1u));
            const std::uint32_t have = have_total < until_end ? have_total : until_end;
            if (have_total == 0 || have == 0)
            {
                return status::k_empty;
            }
            taken = count;
            if (taken > have_total)
            {
                if (!partial)
                {
                    return status::k_empty;
                }
                taken = have_total;
            }
            if (taken > have)
            {
                if (!partial)
                {
                    return status::k_insufficient_contiguous;
                }
                taken = have;
            }
            return open_read(control, data, acquired, taken, out);
        }

        std::uint32_t start = 0;
        const status claimed = claim_read(control, taken, &start, true);
        if (claimed != status::k_ok)
        {
            return claimed;
        }
        open_existing_read(control, data, start, taken, out);
        return status::k_ok;
    }

    [[nodiscard]] static status peek(control_type* control, Element* data, Element* destination,
                                     std::uint32_t count)
    {
        if (count == 0)
        {
            return status::k_ok;
        }
        if (destination == nullptr)
        {
            return status::k_invalid_operation;
        }
        policy_section<SyncPolicy> section;
        if (control->m_consumer.m_owner.load(std::memory_order_relaxed) != k_owner_none)
        {
            return status::k_invalid_operation;
        }
        const std::uint32_t published =
            control->m_producer.m_published.load(std::memory_order_acquire);
        const std::uint32_t released =
            control->m_consumer.m_released.load(std::memory_order_relaxed);
        if (published - released < count)
        {
            return status::k_empty;
        }
        const std::uint32_t start = released;
        section_leave_then_copy(destination, data, control->m_capacity, start, count);
        return status::k_ok;
    }

    [[nodiscard]] static status skip(control_type* control, std::uint32_t count)
    {
        if (count == 0)
        {
            return status::k_ok;
        }
        policy_section<SyncPolicy> section;
        if (control->m_consumer.m_owner.load(std::memory_order_relaxed) != k_owner_none)
        {
            return status::k_invalid_operation;
        }
        const std::uint32_t published =
            control->m_producer.m_published.load(std::memory_order_acquire);
        const std::uint32_t released =
            control->m_consumer.m_released.load(std::memory_order_relaxed);
        if (published - released < count)
        {
            return status::k_empty;
        }
        const std::uint32_t next = released + count;
        control->m_consumer.m_acquired.store(next, std::memory_order_relaxed);
        control->m_consumer.m_released.store(next, std::memory_order_release);
        return status::k_ok;
    }

    [[nodiscard]] static status rebase_if_idle(control_type* control, std::uint32_t cursor)
    {
        policy_section<SyncPolicy> section;
        if (control->m_producer.m_owner.load(std::memory_order_relaxed) != k_owner_none ||
            control->m_consumer.m_owner.load(std::memory_order_relaxed) != k_owner_none)
        {
            return status::k_device_owned;
        }
        const std::uint32_t published =
            control->m_producer.m_published.load(std::memory_order_relaxed);
        const std::uint32_t reserved =
            control->m_producer.m_reserved.load(std::memory_order_relaxed);
        const std::uint32_t released =
            control->m_consumer.m_released.load(std::memory_order_relaxed);
        const std::uint32_t acquired =
            control->m_consumer.m_acquired.load(std::memory_order_relaxed);
        if (published != released || reserved != published || acquired != released)
        {
            return status::k_invalid_operation;
        }
        control->m_producer.m_published.store(cursor, std::memory_order_relaxed);
        control->m_producer.m_reserved.store(cursor, std::memory_order_relaxed);
        control->m_consumer.m_released.store(cursor, std::memory_order_relaxed);
        control->m_consumer.m_acquired.store(cursor, std::memory_order_relaxed);
        return status::k_ok;
    }

    [[nodiscard]] static status reset(control_type* control)
    {
        policy_section<SyncPolicy> section;
        const std::uint32_t producer_owner =
            control->m_producer.m_owner.load(std::memory_order_relaxed);
        const std::uint32_t consumer_owner =
            control->m_consumer.m_owner.load(std::memory_order_relaxed);
        if (producer_owner == k_owner_external || consumer_owner == k_owner_external)
        {
            return status::k_device_owned;
        }
        if (producer_owner != k_owner_none || consumer_owner != k_owner_none)
        {
            return status::k_invalid_operation;
        }
        control->m_producer.m_published.store(0, std::memory_order_relaxed);
        control->m_producer.m_reserved.store(0, std::memory_order_relaxed);
        control->m_producer.m_ticket.store(0, std::memory_order_relaxed);
        control->m_producer.m_owner.store(k_owner_none, std::memory_order_relaxed);
        control->m_consumer.m_released.store(0, std::memory_order_relaxed);
        control->m_consumer.m_acquired.store(0, std::memory_order_relaxed);
        control->m_consumer.m_ticket.store(0, std::memory_order_relaxed);
        control->m_consumer.m_owner.store(k_owner_none, std::memory_order_relaxed);
        control->m_fault = 0;
        return status::k_ok;
    }

    [[nodiscard]] static status recover_producer(control_type* control, std::uint32_t commit_count)
    {
        policy_section<SyncPolicy> section;
        if (control->m_producer.m_owner.load(std::memory_order_relaxed) != k_owner_external)
        {
            return status::k_invalid_operation;
        }
        const std::uint32_t published =
            control->m_producer.m_published.load(std::memory_order_relaxed);
        const std::uint32_t reserved =
            control->m_producer.m_reserved.load(std::memory_order_relaxed);
        if (commit_count > reserved - published)
        {
            return status::k_invalid_operation;
        }
        const std::uint32_t next = published + commit_count;
        control->m_producer.m_published.store(next, std::memory_order_release);
        control->m_producer.m_reserved.store(next, std::memory_order_relaxed);
        control->m_producer.m_owner.store(k_owner_none, std::memory_order_relaxed);
        control->m_producer.m_ticket.store(0, std::memory_order_relaxed);
        if (control->m_fault == static_cast<std::uint32_t>(status::k_device_owned))
        {
            control->m_fault = 0;
        }
        return status::k_ok;
    }

    [[nodiscard]] static status recover_consumer(control_type* control, std::uint32_t release_count)
    {
        policy_section<SyncPolicy> section;
        if (control->m_consumer.m_owner.load(std::memory_order_relaxed) != k_owner_external)
        {
            return status::k_invalid_operation;
        }
        const std::uint32_t released =
            control->m_consumer.m_released.load(std::memory_order_relaxed);
        const std::uint32_t acquired =
            control->m_consumer.m_acquired.load(std::memory_order_relaxed);
        if (release_count > acquired - released)
        {
            return status::k_invalid_operation;
        }
        const std::uint32_t next = released + release_count;
        control->m_consumer.m_released.store(next, std::memory_order_release);
        control->m_consumer.m_acquired.store(next, std::memory_order_relaxed);
        control->m_consumer.m_owner.store(k_owner_none, std::memory_order_relaxed);
        control->m_consumer.m_ticket.store(0, std::memory_order_relaxed);
        if (control->m_fault == static_cast<std::uint32_t>(status::k_device_owned))
        {
            control->m_fault = 0;
        }
        return status::k_ok;
    }

    static void initialise_control(control_type* control, std::uint32_t capacity,
                                   std::uint32_t data_offset)
    {
        control->m_layout_version = k_spsc_layout_version;
        control->m_capacity = capacity;
        control->m_element_size = static_cast<std::uint32_t>(sizeof(Element));
        control->m_element_align = static_cast<std::uint32_t>(alignof(Element));
        control->m_data_offset = data_offset;
        control->m_fault = 0;
        std::atomic_ref<std::uint32_t> magic(control->m_magic);
        magic.store(k_spsc_magic, std::memory_order_release);
    }

    [[nodiscard]] static status check_attached(control_type* control, std::size_t bytes)
    {
        std::atomic_ref<std::uint32_t> magic(control->m_magic);
        if (magic.load(std::memory_order_acquire) != k_spsc_magic)
        {
            return status::k_invalid_configuration;
        }
        if (control->m_layout_version != k_spsc_layout_version ||
            control->m_element_size != sizeof(Element) ||
            control->m_element_align != alignof(Element) || control->m_capacity == 0 ||
            (control->m_capacity & (control->m_capacity - 1u)) != 0)
        {
            return status::k_invalid_configuration;
        }
        const std::size_t offset = control->m_data_offset;
        const std::size_t needed = offset + sizeof(Element) * control->m_capacity;
        if (offset < sizeof(control_type) || needed < offset || needed > bytes)
        {
            return status::k_invalid_configuration;
        }
        return status::k_ok;
    }

private:
    [[nodiscard]] static status claim_write(control_type* control, std::uint32_t count,
                                            std::uint32_t* start, bool keep_owner)
    {
        policy_section<SyncPolicy> section;
        const std::uint32_t owner = control->m_producer.m_owner.load(std::memory_order_relaxed);
        if (owner != k_owner_none)
        {
            return owner == k_owner_external ? status::k_device_owned : status::k_invalid_operation;
        }
        const std::uint32_t reserved =
            control->m_producer.m_reserved.load(std::memory_order_relaxed);
        const std::uint32_t released =
            control->m_consumer.m_released.load(std::memory_order_acquire);
        if (count > control->m_capacity - (reserved - released))
        {
            return status::k_full;
        }
        *start = reserved;
        control->m_producer.m_reserved.store(reserved + count, std::memory_order_relaxed);
        if (keep_owner)
        {
            const std::uint32_t ticket = next_ticket(control->m_producer.m_ticket);
            control->m_producer.m_ticket.store(ticket, std::memory_order_relaxed);
            control->m_producer.m_owner.store(k_owner_software, std::memory_order_relaxed);
        }
        else
        {
            control->m_producer.m_owner.store(k_owner_software, std::memory_order_relaxed);
        }
        return status::k_ok;
    }

    [[nodiscard]] static status claim_read(control_type* control, std::uint32_t count,
                                           std::uint32_t* start, bool keep_owner)
    {
        policy_section<SyncPolicy> section;
        const std::uint32_t owner = control->m_consumer.m_owner.load(std::memory_order_relaxed);
        if (owner != k_owner_none)
        {
            return owner == k_owner_external ? status::k_device_owned : status::k_invalid_operation;
        }
        const std::uint32_t published =
            control->m_producer.m_published.load(std::memory_order_acquire);
        const std::uint32_t acquired =
            control->m_consumer.m_acquired.load(std::memory_order_relaxed);
        if (count > published - acquired)
        {
            return status::k_empty;
        }
        *start = acquired;
        control->m_consumer.m_acquired.store(acquired + count, std::memory_order_relaxed);
        control->m_consumer.m_owner.store(k_owner_software, std::memory_order_relaxed);
        if (keep_owner)
        {
            const std::uint32_t ticket = next_ticket(control->m_consumer.m_ticket);
            control->m_consumer.m_ticket.store(ticket, std::memory_order_relaxed);
        }
        return status::k_ok;
    }

    [[nodiscard]] static std::uint32_t next_ticket(detail::cursor<SyncPolicy::k_atomic>& ticket)
    {
        const std::uint32_t next = ticket.load(std::memory_order_relaxed) + 1u;
        return next == 0u ? 1u : next;
    }

    static void open_existing_write(control_type* control, Element* data, std::uint32_t start,
                                    std::uint32_t count, write_reservation* out)
    {
        out->m_control = control;
        out->m_data = data;
        out->m_capacity = control->m_capacity;
        out->m_ticket = control->m_producer.m_ticket.load(std::memory_order_relaxed);
        out->m_start = start;
        out->m_count = count;
        out->m_committed = 0;
        out->m_external = false;
        out->m_active = true;
    }

    static void open_existing_read(control_type* control, Element* data, std::uint32_t start,
                                   std::uint32_t count, read_reservation* out)
    {
        out->m_control = control;
        out->m_data = data;
        out->m_capacity = control->m_capacity;
        out->m_ticket = control->m_consumer.m_ticket.load(std::memory_order_relaxed);
        out->m_start = start;
        out->m_count = count;
        out->m_released = 0;
        out->m_external = false;
        out->m_active = true;
    }

    [[nodiscard]] static status open_write(control_type* control, Element* data,
                                           std::uint32_t start, std::uint32_t count,
                                           write_reservation* out)
    {
        const std::uint32_t ticket = next_ticket(control->m_producer.m_ticket);
        control->m_producer.m_reserved.store(start + count, std::memory_order_relaxed);
        control->m_producer.m_ticket.store(ticket, std::memory_order_relaxed);
        control->m_producer.m_owner.store(k_owner_software, std::memory_order_relaxed);
        open_existing_write(control, data, start, count, out);
        return status::k_ok;
    }

    [[nodiscard]] static status open_read(control_type* control, Element* data, std::uint32_t start,
                                          std::uint32_t count, read_reservation* out)
    {
        const std::uint32_t ticket = next_ticket(control->m_consumer.m_ticket);
        control->m_consumer.m_acquired.store(start + count, std::memory_order_relaxed);
        control->m_consumer.m_ticket.store(ticket, std::memory_order_relaxed);
        control->m_consumer.m_owner.store(k_owner_software, std::memory_order_relaxed);
        open_existing_read(control, data, start, count, out);
        return status::k_ok;
    }

    static void section_leave_then_copy(Element* destination, Element* data, std::uint32_t capacity,
                                        std::uint32_t start, std::uint32_t count)
    {
        // The caller holds policy_section, which ends at the end of the full
        // expression that invoked us. Copying under that section would stretch
        // an interrupt mask across the payload, so peek copies after re-reading
        // the published range with a fresh section in peek() itself.
        detail::copy_from(destination, detail::region_at(data, capacity, start, count), count);
    }
};

/// @brief Compile-time SPSC storage. The object is pointer-free and immovable.
template <typename Element, std::uint32_t Capacity, typename SyncPolicy = atomic_concurrent,
          typename LayoutPolicy = isolated_layout>
class spsc_inline
{
    static_assert(Capacity > 0 && (Capacity & (Capacity - 1u)) == 0,
                  "Capacity must be a power of two");
    static_assert(std::is_trivially_copyable_v<Element>, "Element must be trivially copyable");
    static_assert(LayoutPolicy::k_cache_line >= 4 &&
                      (LayoutPolicy::k_cache_line & (LayoutPolicy::k_cache_line - 1u)) == 0,
                  "Cache line must be a power of two and at least 4");
    static_assert(!SyncPolicy::k_atomic || std::atomic<std::uint32_t>::is_always_lock_free,
                  "atomic_concurrent requires lock-free 32-bit atomics");

public:
    using value_type = Element;
    using write_reservation = spsc_write_reservation<Element, SyncPolicy, LayoutPolicy>;
    using read_reservation = spsc_read_reservation<Element, SyncPolicy, LayoutPolicy>;
    using ops = spsc_ops<Element, SyncPolicy, LayoutPolicy>;

    static constexpr bool k_wait_free = true;
    static constexpr bool k_lock_free = SyncPolicy::k_atomic || !SyncPolicy::k_irq_safe;
    static constexpr bool k_multicore = SyncPolicy::k_multicore;
    static constexpr bool k_irq_safe = SyncPolicy::k_irq_safe;

    spsc_inline()
    {
        const auto offset =
            static_cast<std::uint32_t>(reinterpret_cast<unsigned char*>(m_data) -
                                       reinterpret_cast<unsigned char*>(&m_control));
        ops::initialise_control(&m_control, Capacity, offset);
    }

    spsc_inline(const spsc_inline&) = delete;
    spsc_inline& operator=(const spsc_inline&) = delete;
    spsc_inline(spsc_inline&&) = delete;
    spsc_inline& operator=(spsc_inline&&) = delete;

    [[nodiscard]] static constexpr std::uint32_t capacity()
    {
        return Capacity;
    }

    [[nodiscard]] static constexpr std::size_t storage_bytes()
    {
        return sizeof(spsc_inline);
    }

    [[nodiscard]] static constexpr std::size_t control_bytes()
    {
        return sizeof(spsc_control<SyncPolicy, LayoutPolicy>);
    }

    [[nodiscard]] std::uint32_t writable_count()
    {
        return ops::writable_count(&m_control);
    }

    [[nodiscard]] std::uint32_t readable_count()
    {
        return ops::readable_count(&m_control);
    }

    [[nodiscard]] status fault() const
    {
        return static_cast<status>(m_control.m_fault);
    }

    [[nodiscard]] status write(const Element* source, std::uint32_t count)
    {
        return ops::write(&m_control, m_data, source, count);
    }

    [[nodiscard]] status read(Element* destination, std::uint32_t count)
    {
        return ops::read(&m_control, m_data, destination, count);
    }

    [[nodiscard]] status write_partial(const Element* source, std::uint32_t count,
                                       std::uint32_t* written)
    {
        if (written == nullptr)
        {
            return status::k_invalid_operation;
        }
        const std::uint32_t space = writable_count();
        if (space == 0 || count == 0)
        {
            *written = 0;
            return count == 0 ? status::k_ok : status::k_full;
        }
        const std::uint32_t taken = count < space ? count : space;
        const status result = write(source, taken);
        *written = result == status::k_ok ? taken : 0u;
        return result;
    }

    [[nodiscard]] status read_partial(Element* destination, std::uint32_t count,
                                      std::uint32_t* read_count)
    {
        if (read_count == nullptr)
        {
            return status::k_invalid_operation;
        }
        const std::uint32_t space = readable_count();
        if (space == 0 || count == 0)
        {
            *read_count = 0;
            return count == 0 ? status::k_ok : status::k_empty;
        }
        const std::uint32_t taken = count < space ? count : space;
        const status result = read(destination, taken);
        *read_count = result == status::k_ok ? taken : 0u;
        return result;
    }

    [[nodiscard]] status push(const Element& item)
    {
        return write(&item, 1);
    }

    [[nodiscard]] status pop(Element& item)
    {
        return read(&item, 1);
    }

    [[nodiscard]] status peek(Element* destination, std::uint32_t count)
    {
        return ops::peek(&m_control, m_data, destination, count);
    }

    [[nodiscard]] status skip(std::uint32_t count)
    {
        return ops::skip(&m_control, count);
    }

    [[nodiscard]] status reserve_write(std::uint32_t count, write_reservation* out)
    {
        return ops::reserve_write(&m_control, m_data, count, false, false, out);
    }

    [[nodiscard]] status reserve_write_contiguous(std::uint32_t count, write_reservation* out)
    {
        return ops::reserve_write(&m_control, m_data, count, true, false, out);
    }

    [[nodiscard]] status reserve_write_contiguous_partial(std::uint32_t count,
                                                          write_reservation* out)
    {
        return ops::reserve_write(&m_control, m_data, count, true, true, out);
    }

    [[nodiscard]] status reserve_read(std::uint32_t count, read_reservation* out)
    {
        return ops::reserve_read(&m_control, m_data, count, false, false, out);
    }

    [[nodiscard]] status reserve_read_contiguous(std::uint32_t count, read_reservation* out)
    {
        return ops::reserve_read(&m_control, m_data, count, true, false, out);
    }

    [[nodiscard]] status reserve_read_contiguous_partial(std::uint32_t count, read_reservation* out)
    {
        return ops::reserve_read(&m_control, m_data, count, true, true, out);
    }

    [[nodiscard]] status rebase_if_idle(std::uint32_t cursor)
    {
        return ops::rebase_if_idle(&m_control, cursor);
    }

    [[nodiscard]] status reset()
    {
        return ops::reset(&m_control);
    }

    [[nodiscard]] status recover_producer(std::uint32_t commit_count)
    {
        return ops::recover_producer(&m_control, commit_count);
    }

    [[nodiscard]] status recover_consumer(std::uint32_t release_count)
    {
        return ops::recover_consumer(&m_control, release_count);
    }

    [[nodiscard]] spsc_control<SyncPolicy, LayoutPolicy>* control()
    {
        return &m_control;
    }

    [[nodiscard]] Element* data()
    {
        return m_data;
    }

private:
    spsc_control<SyncPolicy, LayoutPolicy> m_control{};
    alignas(Element) Element m_data[Capacity];
};

/// @brief Handle over caller-owned storage. The handle holds pointers; the region does not.
template <typename Element, typename SyncPolicy = atomic_concurrent,
          typename LayoutPolicy = isolated_layout>
class spsc_view
{
    static_assert(std::is_trivially_copyable_v<Element>, "Element must be trivially copyable");
    static_assert(!SyncPolicy::k_atomic || std::atomic<std::uint32_t>::is_always_lock_free,
                  "atomic_concurrent requires lock-free 32-bit atomics");

public:
    using value_type = Element;
    using control_type = spsc_control<SyncPolicy, LayoutPolicy>;
    using write_reservation = spsc_write_reservation<Element, SyncPolicy, LayoutPolicy>;
    using read_reservation = spsc_read_reservation<Element, SyncPolicy, LayoutPolicy>;
    using ops = spsc_ops<Element, SyncPolicy, LayoutPolicy>;

    spsc_view() = default;

    [[nodiscard]] static std::size_t bytes_required(std::uint32_t capacity)
    {
        constexpr std::size_t control_bytes = sizeof(control_type);
        constexpr std::size_t data_align =
            LayoutPolicy::k_isolate
                ? (alignof(Element) > LayoutPolicy::k_cache_line ? alignof(Element)
                                                                 : LayoutPolicy::k_cache_line)
                : alignof(Element);
        const std::size_t offset = (control_bytes + data_align - 1u) & ~(data_align - 1u);
        return offset + sizeof(Element) * static_cast<std::size_t>(capacity);
    }

    [[nodiscard]] static status init(void* region, std::size_t bytes, std::uint32_t capacity,
                                     spsc_view* out)
    {
        if (region == nullptr || out == nullptr || capacity == 0 ||
            (capacity & (capacity - 1u)) != 0 || bytes < bytes_required(capacity))
        {
            return status::k_invalid_configuration;
        }
        if (reinterpret_cast<std::uintptr_t>(region) % alignof(control_type) != 0)
        {
            return status::k_invalid_configuration;
        }
        auto* control = new (region) control_type{};
        const auto offset = static_cast<std::uint32_t>(
            bytes_required(capacity) - sizeof(Element) * static_cast<std::size_t>(capacity));
        ops::initialise_control(control, capacity, offset);
        out->m_control = control;
        out->m_data = reinterpret_cast<Element*>(static_cast<unsigned char*>(region) + offset);
        return status::k_ok;
    }

    /// @brief Bind to an existing region. Does not construct or reset cursors.
    [[nodiscard]] static status attach(void* region, std::size_t bytes, spsc_view* out)
    {
        if (region == nullptr || out == nullptr || bytes < sizeof(control_type))
        {
            return status::k_invalid_configuration;
        }
        if (reinterpret_cast<std::uintptr_t>(region) % alignof(control_type) != 0)
        {
            return status::k_invalid_configuration;
        }
        auto* control = reinterpret_cast<control_type*>(region);
        const status checked = ops::check_attached(control, bytes);
        if (checked != status::k_ok)
        {
            return checked;
        }
        out->m_control = control;
        out->m_data = reinterpret_cast<Element*>(static_cast<unsigned char*>(region) +
                                                 control->m_data_offset);
        return status::k_ok;
    }

    [[nodiscard]] bool bound() const
    {
        return m_control != nullptr;
    }

    [[nodiscard]] std::uint32_t capacity() const
    {
        return m_control == nullptr ? 0u : m_control->m_capacity;
    }

    [[nodiscard]] std::uint32_t writable_count()
    {
        return ops::writable_count(m_control);
    }

    [[nodiscard]] std::uint32_t readable_count()
    {
        return ops::readable_count(m_control);
    }

    [[nodiscard]] status fault() const
    {
        return static_cast<status>(m_control->m_fault);
    }

    [[nodiscard]] status write(const Element* source, std::uint32_t count)
    {
        return ops::write(m_control, m_data, source, count);
    }

    [[nodiscard]] status read(Element* destination, std::uint32_t count)
    {
        return ops::read(m_control, m_data, destination, count);
    }

    [[nodiscard]] status push(const Element& item)
    {
        return write(&item, 1);
    }

    [[nodiscard]] status pop(Element& item)
    {
        return read(&item, 1);
    }

    [[nodiscard]] status reserve_write(std::uint32_t count, write_reservation* out)
    {
        return ops::reserve_write(m_control, m_data, count, false, false, out);
    }

    [[nodiscard]] status reserve_read(std::uint32_t count, read_reservation* out)
    {
        return ops::reserve_read(m_control, m_data, count, false, false, out);
    }

    [[nodiscard]] status reserve_write_contiguous(std::uint32_t count, write_reservation* out)
    {
        return ops::reserve_write(m_control, m_data, count, true, false, out);
    }

    [[nodiscard]] status reset()
    {
        return ops::reset(m_control);
    }

    [[nodiscard]] Element* data() const
    {
        return m_data;
    }

private:
    control_type* m_control{nullptr};
    Element* m_data{nullptr};
};

template <std::uint32_t Capacity, typename SyncPolicy = atomic_concurrent,
          typename LayoutPolicy = isolated_layout>
using byte_ring = spsc_inline<std::uint8_t, Capacity, SyncPolicy, LayoutPolicy>;

} // namespace ouroboros
