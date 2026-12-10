// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#pragma once

/// @file cache_maintenance.hpp
/// @brief Injected cache maintenance for DMA hand-off.
///
/// Ouroboros does not execute platform cache instructions and does not decide
/// whether memory is physically DMA-accessible. The application or platform
/// supplies clean and invalidate operations.
///
/// Clean may write back adjacent dirty bytes that share a cache line. That
/// preserves those bytes. Invalidate is refused unless every requested span
/// covers whole cache lines, because invalidating a partial line can discard
/// adjacent live data or retain stale adjacent bytes.

#include "ouroboros/status.hpp"

#include <cstddef>
#include <cstdint>

namespace ouroboros
{

/// @brief Platform cache operations. Null functions are rejected, not skipped.
struct cache_ops
{
    void (*clean)(void* address, std::size_t length, void* context);
    void (*invalidate)(void* address, std::size_t length, void* context);
    void* context;
    std::uint32_t line_bytes;
};

/// @brief One contiguous element span.
template <typename Element>
struct element_span
{
    Element* data;
    std::uint32_t count;
};

/// @brief At most two spans. The second is used when a reservation wraps.
template <typename Element>
struct element_region
{
    element_span<Element> first{};
    element_span<Element> second{};
};

namespace detail
{

[[nodiscard]] inline bool covers_whole_lines(const void* address, std::size_t length,
                                             std::uint32_t line_bytes)
{
    const auto begin = reinterpret_cast<std::uintptr_t>(address);
    return line_bytes != 0 && (line_bytes & (line_bytes - 1u)) == 0 && (begin % line_bytes) == 0 &&
           (length % line_bytes) == 0;
}

inline void round_to_lines(const void* address, std::size_t length, std::uint32_t line_bytes,
                           std::uintptr_t* begin_out, std::size_t* length_out)
{
    const auto begin = reinterpret_cast<std::uintptr_t>(address);
    const auto aligned = begin & ~(static_cast<std::uintptr_t>(line_bytes) - 1u);
    const auto end = begin + length;
    const auto aligned_end =
        (end + line_bytes - 1u) & ~(static_cast<std::uintptr_t>(line_bytes) - 1u);
    *begin_out = aligned;
    *length_out = static_cast<std::size_t>(aligned_end - aligned);
}

} // namespace detail

/// @brief Write back the lines covering a span so a device can read them.
template <typename Element>
[[nodiscard]] inline status clean_for_device_read(element_span<Element> span, const cache_ops& ops)
{
    if (span.count == 0)
    {
        return status::k_ok;
    }
    if (ops.clean == nullptr || span.data == nullptr || ops.line_bytes < 4 ||
        (ops.line_bytes & (ops.line_bytes - 1u)) != 0)
    {
        return status::k_invalid_operation;
    }
    std::uintptr_t begin = 0;
    std::size_t length = 0;
    detail::round_to_lines(span.data, sizeof(Element) * span.count, ops.line_bytes, &begin,
                           &length);
    ops.clean(reinterpret_cast<void*>(begin), length, ops.context);
    return status::k_ok;
}

/// @brief Invalidate whole lines a device has written. Partial lines are refused.
template <typename Element>
[[nodiscard]] inline status invalidate_for_device_write(element_span<Element> span,
                                                        const cache_ops& ops)
{
    if (span.count == 0)
    {
        return status::k_ok;
    }
    if (ops.invalidate == nullptr || span.data == nullptr)
    {
        return status::k_invalid_operation;
    }
    const std::size_t length = sizeof(Element) * span.count;
    if (!detail::covers_whole_lines(span.data, length, ops.line_bytes))
    {
        return status::k_invalid_operation;
    }
    ops.invalidate(span.data, length, ops.context);
    return status::k_ok;
}

/// @brief Clean both spans of a region.
template <typename Element>
[[nodiscard]] inline status clean_region_for_device_read(const element_region<Element>& region,
                                                         const cache_ops& ops)
{
    const status first = clean_for_device_read(region.first, ops);
    if (first != status::k_ok)
    {
        return first;
    }
    return clean_for_device_read(region.second, ops);
}

/// @brief Invalidate both spans of a region, or neither if either span is partial.
template <typename Element>
[[nodiscard]] inline status
invalidate_region_for_device_write(const element_region<Element>& region, const cache_ops& ops)
{
    const status first = invalidate_for_device_write(region.first, ops);
    if (first != status::k_ok)
    {
        return first;
    }
    return invalidate_for_device_write(region.second, ops);
}

} // namespace ouroboros
