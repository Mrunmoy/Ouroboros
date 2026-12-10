// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>

#pragma once

/// @file sync_policy.hpp
/// @brief Independently selectable synchronisation policies.
///
/// single_context is one execution context. It is not ISR-safe and not
/// multicore-safe.
/// atomic_concurrent uses lock-free 32-bit atomics and is the multicore policy.
/// It is ISR-safe only where those atomics are lock-free and the element copy
/// itself is acceptable in that context. It is not wait-free for MPSC or SPMC.
/// irq_mask is a single-core critical section. It is not multicore
/// synchronisation. The enter/leave functions must mask every execution
/// context that touches the ring, and they must not be empty if an interrupt
/// can enter the ring.

#include <cstdint>

namespace ouroboros
{

/// @brief Plain cursors. One context only.
struct single_context
{
    static constexpr bool k_atomic = false;
    static constexpr bool k_multicore = false;
    static constexpr bool k_irq_safe = false;
    static constexpr std::uint32_t k_max_retries = 1;

    static void enter() {}

    static void leave() {}
};

/// @brief Lock-free 32-bit atomics for cross-core SPSC, MPSC, and SPMC.
struct atomic_concurrent
{
    static constexpr bool k_atomic = true;
    static constexpr bool k_multicore = true;
    static constexpr bool k_irq_safe = true;
    static constexpr std::uint32_t k_max_retries = 1024;

    static void enter() {}

    static void leave() {}
};

/// @brief Enters a sync policy for the lifetime of the guard.
template <typename SyncPolicy>
struct policy_section
{
    policy_section()
    {
        SyncPolicy::enter();
    }

    ~policy_section()
    {
        SyncPolicy::leave();
    }

    policy_section(const policy_section&) = delete;
    policy_section& operator=(const policy_section&) = delete;
};

/// @brief Single-core interrupt mask. Enter and Leave are callable stateless functions.
template <auto Enter, auto Leave>
struct irq_mask
{
    static constexpr bool k_atomic = false;
    static constexpr bool k_multicore = false;
    static constexpr bool k_irq_safe = true;
    static constexpr std::uint32_t k_max_retries = 1;

    static void enter()
    {
        Enter();
    }

    static void leave()
    {
        Leave();
    }
};

} // namespace ouroboros
