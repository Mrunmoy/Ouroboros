// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#pragma once

/// @file cursor.hpp
/// @brief 32-bit ring cursors. Atomic and plain specialisations share a call shape.

#include <atomic>
#include <cstdint>

namespace ouroboros::detail
{

template <bool Atomic>
struct cursor;

template <>
struct cursor<false>
{
    std::uint32_t m_value{0};

    [[nodiscard]] std::uint32_t load(std::memory_order /*order*/) const
    {
        return m_value;
    }

    void store(std::uint32_t value, std::memory_order /*order*/)
    {
        m_value = value;
    }
};

template <>
struct cursor<true>
{
    std::atomic<std::uint32_t> m_value{0};

    [[nodiscard]] std::uint32_t load(std::memory_order order) const
    {
        return m_value.load(order);
    }

    void store(std::uint32_t value, std::memory_order order)
    {
        m_value.store(value, order);
    }
};

/// @brief Distance classification that stays valid across uint32 wrap.
/// @note A signed cast of (sequence - position) reports a stale cursor as
///       "behind" once the gap crosses 2^31. Callers must treat k_ahead as
///       "reload", not as full or empty.
enum class cursor_relation
{
    k_match,
    k_behind,
    k_ahead
};

[[nodiscard]] constexpr cursor_relation
relate_cursor(std::uint32_t position, std::uint32_t sequence, std::uint32_t capacity)
{
    if (sequence == position)
    {
        return cursor_relation::k_match;
    }
    const std::uint32_t behind = position - sequence;
    if (behind > 0 && behind <= capacity)
    {
        return cursor_relation::k_behind;
    }
    return cursor_relation::k_ahead;
}

} // namespace ouroboros::detail
