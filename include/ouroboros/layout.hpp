// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#pragma once

/// @file layout.hpp
/// @brief Compact and cache-isolated counter placement.
///
/// Compact layout keeps cursors adjacent for single-core MCUs.
/// Isolated layout places producer and consumer cursors on separate cache
/// lines. Neither layout allocates memory.

#include <cstdint>

namespace ouroboros
{

/// @brief Counter padding and alignment policy.
template <std::uint32_t CacheLineBytes, bool IsolateCounters>
struct layout_policy
{
    static constexpr std::uint32_t k_cache_line = CacheLineBytes;
    static constexpr bool k_isolate = IsolateCounters;
};

/// @brief Adjacent cursors. Suitable for a single-core MCU.
using compact_layout = layout_policy<4, false>;

/// @brief Producer and consumer cursors on separate 64-byte lines.
using isolated_layout = layout_policy<64, true>;

/// @brief Isolated layout for cores with 128-byte cache lines.
using isolated_layout_128 = layout_policy<128, true>;

} // namespace ouroboros
