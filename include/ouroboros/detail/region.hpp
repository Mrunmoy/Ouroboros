// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#pragma once

/// @file region.hpp
/// @brief Physical spans for a logical index range, including ring wrap.

#include "ouroboros/cache_maintenance.hpp"

#include <cstdint>
#include <cstring>

namespace ouroboros::detail
{

template <typename Element>
[[nodiscard]] inline element_region<Element> region_at(Element* data, std::uint32_t capacity,
                                                       std::uint32_t index, std::uint32_t count)
{
    element_region<Element> region{};
    if (count == 0 || data == nullptr || capacity == 0)
    {
        return region;
    }
    const std::uint32_t mask = capacity - 1u;
    const std::uint32_t offset = index & mask;
    const std::uint32_t until_end = capacity - offset;
    const std::uint32_t first = count < until_end ? count : until_end;
    region.first = element_span<Element>{data + offset, first};
    if (first < count)
    {
        region.second = element_span<Element>{data, count - first};
    }
    return region;
}

template <typename Element>
inline void copy_into(const element_region<Element>& region, const Element* source,
                      std::uint32_t count)
{
    const std::uint32_t first = region.first.count < count ? region.first.count : count;
    if (first != 0)
    {
        std::memcpy(region.first.data, source, sizeof(Element) * first);
    }
    if (first < count)
    {
        std::memcpy(region.second.data, source + first, sizeof(Element) * (count - first));
    }
}

template <typename Element>
inline void copy_from(Element* destination, const element_region<Element>& region,
                      std::uint32_t count)
{
    const std::uint32_t first = region.first.count < count ? region.first.count : count;
    if (first != 0)
    {
        std::memcpy(destination, region.first.data, sizeof(Element) * first);
    }
    if (first < count)
    {
        std::memcpy(destination + first, region.second.data, sizeof(Element) * (count - first));
    }
}

[[nodiscard]] inline std::uint32_t contiguous_available(std::uint32_t index, std::uint32_t released,
                                                        std::uint32_t capacity)
{
    const std::uint32_t free_count = capacity - (index - released);
    const std::uint32_t until_end = capacity - (index & (capacity - 1u));
    return free_count < until_end ? free_count : until_end;
}

} // namespace ouroboros::detail
