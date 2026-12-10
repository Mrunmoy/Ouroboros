// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#pragma once

/// @file version.hpp
/// @brief Library version. v1.0.0 remains the tagged legacy release. This line is v2.0.0.

#include <cstdint>

namespace ouroboros
{

/// @brief Compile-time version of this source tree.
struct version
{
    static constexpr std::uint8_t k_major = 2;
    static constexpr std::uint8_t k_minor = 0;
    static constexpr std::uint8_t k_patch = 0;
    static constexpr std::uint32_t k_packed = (static_cast<std::uint32_t>(k_major) << 16) |
                                              (static_cast<std::uint32_t>(k_minor) << 8) | k_patch;
};

} // namespace ouroboros
