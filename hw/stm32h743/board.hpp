// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrumoy@gmail.com>

#pragma once

#include "ouroboros/cache_maintenance.hpp"

#include <cstddef>
#include <cstdint>

namespace h743
{

inline constexpr std::uint32_t k_cache_line = 32;
inline constexpr std::uint32_t k_cpu_hz = 400000000;

void board_init();
void uart_write(const char* text);
void uart_u32(std::uint32_t value);
void led_toggle();

[[nodiscard]] std::uint32_t cycles();
[[nodiscard]] std::uint64_t cycles64();
void delay_cycles(std::uint32_t cycles);

[[nodiscard]] ouroboros::cache_ops cache();

[[nodiscard]] bool dma_m2m(const void* source, void* destination, std::uint32_t bytes);
[[nodiscard]] bool usart_dma_tx(const void* source, std::uint32_t bytes);
[[nodiscard]] bool dma_idle();
[[nodiscard]] std::uint32_t dma_flags();

void timers_stop();
void timer6_start(std::uint32_t arr);
void timer7_start(std::uint32_t arr);

[[nodiscard]] std::uint32_t stack_used_bytes();
[[nodiscard]] std::uint32_t stack_size_bytes();
[[nodiscard]] std::uint32_t chip_id();
[[nodiscard]] std::uint32_t cache_line_bytes();

void irq_mask_enter();
void irq_mask_leave();

} // namespace h743
