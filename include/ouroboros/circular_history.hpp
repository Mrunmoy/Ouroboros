// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#pragma once

/// @file circular_history.hpp
/// @brief Bounded overwrite history for pre-trigger capture.
///
/// This is not a FIFO. A write past capacity overwrites the oldest sample
/// unless that sample is owned by a snapshot or was retained because a
/// snapshot still covers its slot. Overwrite of owned memory returns
/// k_device_owned and leaves the history unchanged.
///
/// One writer. One snapshot at a time. copy_chronological() is for the writer
/// context or a quiesced history; it is not a concurrent reader. The snapshot
/// spans remain stable until release because the writer will not reuse them.

#include "ouroboros/detail/region.hpp"
#include "ouroboros/status.hpp"

#include <cstdint>
#include <cstring>
#include <type_traits>

namespace ouroboros
{

template <typename Element, std::uint32_t Capacity>
class history_snapshot;

template <typename Element, std::uint32_t Capacity>
class circular_history
{
    static_assert(Capacity > 0 && (Capacity & (Capacity - 1u)) == 0,
                  "Capacity must be a power of two");
    static_assert(std::is_trivially_copyable_v<Element>, "Element must be trivially copyable");

    static constexpr std::uint32_t k_mask = Capacity - 1u;

public:
    using value_type = Element;
    using snapshot = history_snapshot<Element, Capacity>;

    circular_history() = default;
    circular_history(const circular_history&) = delete;
    circular_history& operator=(const circular_history&) = delete;

    [[nodiscard]] static constexpr std::uint32_t capacity()
    {
        return Capacity;
    }

    [[nodiscard]] static constexpr std::size_t storage_bytes()
    {
        return sizeof(circular_history);
    }

    [[nodiscard]] std::uint32_t size() const
    {
        return m_end - m_begin;
    }

    [[nodiscard]] bool pinned() const
    {
        return m_pinned;
    }

    /// @brief Retain the sample. Overwrites the oldest unpinned sample when full.
    [[nodiscard]] status write(const Element& sample)
    {
        if (m_pinned && m_end == m_pin_begin + Capacity)
        {
            return status::k_device_owned;
        }
        if (!m_pinned && (m_end - m_begin) == Capacity)
        {
            ++m_begin;
        }
        std::memcpy(&m_samples[m_end & k_mask], &sample, sizeof(Element));
        ++m_end;
        return status::k_ok;
    }

    [[nodiscard]] status pin(snapshot* out);

    [[nodiscard]] status copy_chronological(Element* destination,
                                            std::uint32_t destination_capacity,
                                            std::uint32_t* copied) const
    {
        if (copied == nullptr || (destination == nullptr && size() != 0))
        {
            return status::k_invalid_operation;
        }
        const std::uint32_t available = size();
        if (available > destination_capacity)
        {
            return status::k_full;
        }
        const element_region<Element> region =
            detail::region_at(const_cast<Element*>(m_samples), Capacity, m_begin, available);
        detail::copy_from(destination, region, available);
        *copied = available;
        return status::k_ok;
    }

    [[nodiscard]] status release_pin(std::uint32_t ticket)
    {
        if (!m_pinned || ticket != m_pin_ticket)
        {
            return status::k_invalid_reservation;
        }
        m_pinned = false;
        m_pin_ticket = 0;
        return status::k_ok;
    }

private:
    friend class history_snapshot<Element, Capacity>;

    Element m_samples[Capacity]{};
    std::uint32_t m_begin{0};
    std::uint32_t m_end{0};
    std::uint32_t m_pin_begin{0};
    std::uint32_t m_pin_end{0};
    std::uint32_t m_pin_ticket{0};
    bool m_pinned{false};
};

/// @brief Move-only view of a pinned chronological window.
template <typename Element, std::uint32_t Capacity>
class history_snapshot
{
public:
    history_snapshot() = default;
    history_snapshot(const history_snapshot&) = delete;
    history_snapshot& operator=(const history_snapshot&) = delete;

    history_snapshot(history_snapshot&& other) noexcept
    {
        move_from(other);
    }

    history_snapshot& operator=(history_snapshot&& other) noexcept
    {
        if (this != &other)
        {
            release_silent();
            move_from(other);
        }
        return *this;
    }

    ~history_snapshot()
    {
        release_silent();
    }

    [[nodiscard]] bool active() const
    {
        return m_active;
    }

    [[nodiscard]] std::uint32_t count() const
    {
        return m_active ? m_count : 0u;
    }

    [[nodiscard]] element_region<Element> spans() const
    {
        if (!m_active)
        {
            return {};
        }
        return detail::region_at(m_data, Capacity, m_begin, m_count);
    }

    [[nodiscard]] status release()
    {
        if (!m_active || m_owner == nullptr)
        {
            return status::k_invalid_reservation;
        }
        const status result = m_owner->release_pin(m_ticket);
        m_active = false;
        m_owner = nullptr;
        return result;
    }

private:
    friend class circular_history<Element, Capacity>;

    void release_silent()
    {
        if (m_active && m_owner != nullptr)
        {
            const status result = m_owner->release_pin(m_ticket);
            if (result != status::k_ok)
            {
                m_owner->m_pin_ticket = m_ticket;
                m_owner->m_pinned = true;
            }
        }
        m_active = false;
        m_owner = nullptr;
    }

    void move_from(history_snapshot& other) noexcept
    {
        m_owner = other.m_owner;
        m_data = other.m_data;
        m_begin = other.m_begin;
        m_count = other.m_count;
        m_ticket = other.m_ticket;
        m_active = other.m_active;
        other.m_active = false;
        other.m_owner = nullptr;
    }

    circular_history<Element, Capacity>* m_owner{nullptr};
    Element* m_data{nullptr};
    std::uint32_t m_begin{0};
    std::uint32_t m_count{0};
    std::uint32_t m_ticket{0};
    bool m_active{false};
};

template <typename Element, std::uint32_t Capacity>
status circular_history<Element, Capacity>::pin(snapshot* out)
{
    if (out == nullptr || out->m_active)
    {
        return status::k_invalid_operation;
    }
    if (m_pinned)
    {
        return status::k_invalid_operation;
    }
    const std::uint32_t next_ticket = m_pin_ticket + 1u == 0u ? 1u : m_pin_ticket + 1u;
    m_pin_begin = m_begin;
    m_pin_end = m_end;
    m_pin_ticket = next_ticket;
    m_pinned = true;
    out->m_owner = this;
    out->m_data = m_samples;
    out->m_begin = m_pin_begin;
    out->m_count = m_pin_end - m_pin_begin;
    out->m_ticket = next_ticket;
    out->m_active = true;
    return status::k_ok;
}

} // namespace ouroboros
