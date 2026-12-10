// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#pragma once

/// @file status.hpp
/// @brief Explicit results for ring operations. Core code does not throw.

#include <cstdint>

namespace ouroboros
{

/// @brief Result of a ring operation.
/// @note k_device_owned means a DMA engine or another context still owns the
///       memory. The caller must not reuse that storage until a quiesced
///       completion or recovery call returns k_ok.
enum class status : std::uint8_t
{
    k_ok = 0,
    k_full,
    k_empty,
    k_insufficient_contiguous,
    k_invalid_reservation,
    k_invalid_operation,
    k_contention,
    k_device_owned,
    k_invalid_configuration
};

[[nodiscard]] constexpr bool succeeded(status code)
{
    return code == status::k_ok;
}

[[nodiscard]] constexpr bool failed(status code)
{
    return code != status::k_ok;
}

} // namespace ouroboros
