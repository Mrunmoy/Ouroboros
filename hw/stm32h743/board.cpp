// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Mrunmoy <mrumoy@gmail.com>

#include "board.hpp"

namespace h743
{
namespace
{

constexpr std::uint32_t k_rcc = 0x58024400;
constexpr std::uint32_t k_pwr = 0x58024800;
constexpr std::uint32_t k_flash_acr = 0x52002000;
constexpr std::uint32_t k_gpioa = 0x58020000;
constexpr std::uint32_t k_gpioh = 0x58021C00;
constexpr std::uint32_t k_usart1 = 0x40011000;
constexpr std::uint32_t k_dma1 = 0x40020000;
constexpr std::uint32_t k_dmamux = 0x40020800;
constexpr std::uint32_t k_tim6 = 0x40001000;
constexpr std::uint32_t k_tim7 = 0x40001400;
constexpr std::uint32_t k_dbgmcu = 0x5C001000;

volatile std::uint32_t& reg(std::uint32_t address)
{
    return *reinterpret_cast<volatile std::uint32_t*>(address);
}

void dsb()
{
    __asm volatile("dsb sy" ::: "memory");
}

void isb()
{
    __asm volatile("isb sy" ::: "memory");
}

void dmb()
{
    __asm volatile("dmb sy" ::: "memory");
}

bool wait_mask(std::uint32_t address, std::uint32_t mask, std::uint32_t spins)
{
    while (spins != 0)
    {
        if ((reg(address) & mask) != 0)
        {
            return true;
        }
        --spins;
    }
    return false;
}

void enable_caches()
{
    reg(0xE000EF50) = 0;
    dsb();
    isb();
    reg(0xE000ED14) |= (1U << 17);
    dsb();
    isb();

    reg(0xE000ED84) = 0;
    dsb();
    const std::uint32_t ccsidr = reg(0xE000ED80);
    std::uint32_t sets = (ccsidr >> 13) & 0x7FFFU;
    std::uint32_t ways = (ccsidr >> 3) & 0x3FFU;
    while (true)
    {
        std::uint32_t way = ways;
        while (true)
        {
            reg(0xE000EF60) = ((sets << 5) & 0x3FE0U) | ((way << 30) & 0xC0000000U);
            if (way == 0)
            {
                break;
            }
            --way;
        }
        if (sets == 0)
        {
            break;
        }
        --sets;
    }
    dsb();
    reg(0xE000ED14) |= (1U << 16);
    dsb();
    isb();
}

void clocks()
{
    reg(0xE000ED88) |= (0xFU << 20);
    reg(k_rcc + 0xF4) |= (1U << 4);
    std::uint32_t cr3 = reg(k_pwr + 0x0C);
    cr3 &= ~1U;
    cr3 |= (1U << 1);
    reg(k_pwr + 0x0C) = cr3;
    if (!wait_mask(k_pwr + 0x18, 1U << 13, 1000000))
    {
        enable_caches();
        return;
    }
    std::uint32_t d3cr = reg(k_pwr + 0x18);
    d3cr &= ~(3U << 14);
    d3cr |= (3U << 14);
    reg(k_pwr + 0x18) = d3cr;
    if (!wait_mask(k_pwr + 0x18, 1U << 13, 1000000))
    {
        enable_caches();
        return;
    }

    reg(k_rcc + 0x00) |= (1U << 16);
    if (!wait_mask(k_rcc + 0x00, 1U << 17, 2000000))
    {
        enable_caches();
        return;
    }

    reg(k_flash_acr) = 4U | (2U << 4);
    reg(k_rcc + 0x18) = (8U << 0) | (4U << 4);
    reg(k_rcc + 0x1C) = (4U << 4) | (4U << 8);
    reg(k_rcc + 0x20) = (4U << 4);

    reg(k_rcc + 0x00) |= 1U;
    reg(k_rcc + 0x10) &= ~0x7U;
    reg(k_rcc + 0x00) &= ~((1U << 24) | (1U << 26) | (1U << 28));

    std::uint32_t ckse = reg(k_rcc + 0x28);
    ckse &= ~0x3U;
    ckse |= 0x2U;
    ckse &= ~(0x3FU << 4);
    ckse |= (5U << 4);
    reg(k_rcc + 0x28) = ckse;
    reg(k_rcc + 0x2C) = (2U << 2) | (1U << 16) | (1U << 17) | (1U << 18);
    reg(k_rcc + 0x30) = 159U | (1U << 9) | (3U << 16) | (1U << 24);
    reg(k_rcc + 0x00) |= (1U << 24);
    if (!wait_mask(k_rcc + 0x00, 1U << 25, 2000000))
    {
        enable_caches();
        return;
    }
    std::uint32_t cfgr = reg(k_rcc + 0x10);
    cfgr &= ~0x7U;
    cfgr |= 0x3U;
    reg(k_rcc + 0x10) = cfgr;
    std::uint32_t spins = 2000000;
    while (((reg(k_rcc + 0x10) >> 3) & 7U) != 3U && spins != 0)
    {
        --spins;
    }
    enable_caches();
}

void usart_init()
{
    reg(k_rcc + 0xE0) |= 1U;
    reg(k_rcc + 0xF0) |= (1U << 4);
    reg(k_gpioa + 0x00) &= ~((3U << 18) | (3U << 20));
    reg(k_gpioa + 0x00) |= (2U << 18) | (2U << 20);
    reg(k_gpioa + 0x08) |= (3U << 18) | (3U << 20);
    reg(k_gpioa + 0x24) &= ~((0xFU << 4) | (0xFU << 8));
    reg(k_gpioa + 0x24) |= (7U << 4) | (7U << 8);
    reg(k_usart1 + 0x0C) = 868U;
    reg(k_usart1 + 0x00) = (1U << 0) | (1U << 2) | (1U << 3);
}

void led_init()
{
    reg(k_rcc + 0xE0) |= (1U << 7);
    reg(k_gpioh + 0x00) &= ~(3U << 14);
    reg(k_gpioh + 0x00) |= (1U << 14);
}

void dwt_init()
{
    reg(0xE000EDFC) |= (1U << 24);
    reg(0xE0001004) = 0;
    reg(0xE0001000) |= 1U;
}

void nvic_enable(std::uint32_t irq, std::uint32_t priority)
{
    auto* const priority_byte = reinterpret_cast<volatile std::uint8_t*>(0xE000E400U + irq);
    *priority_byte = static_cast<std::uint8_t>(priority << 4);
    reg(0xE000E100U + 4U * (irq / 32U)) = 1U << (irq % 32U);
}

std::uint32_t stream_base(std::uint32_t stream)
{
    return k_dma1 + 0x10U + stream * 0x18U;
}

void dma_clock()
{
    reg(k_rcc + 0xD8) |= 1U;
}

std::uint32_t g_dma_flags = 0;

bool wait_stream(std::uint32_t stream, std::uint32_t tc_bit, std::uint32_t te_bit)
{
    const std::uint32_t base = stream_base(stream);
    std::uint32_t spins = 2000000;
    while (spins != 0)
    {
        const std::uint32_t lisr = reg(k_dma1);
        g_dma_flags = lisr;
        if ((lisr & te_bit) != 0)
        {
            return false;
        }
        if ((lisr & tc_bit) != 0 && (reg(base) & 1U) == 0)
        {
            return true;
        }
        --spins;
    }
    g_dma_flags = reg(k_dma1);
    return false;
}

void cache_clean(void* address, std::size_t length, void* /* context */)
{
    auto cursor = reinterpret_cast<std::uintptr_t>(address);
    const auto end = cursor + length;
    while (cursor < end)
    {
        reg(0xE000EF68) = static_cast<std::uint32_t>(cursor);
        cursor += k_cache_line;
    }
    dsb();
    isb();
}

void cache_invalidate(void* address, std::size_t length, void* /* context */)
{
    auto cursor = reinterpret_cast<std::uintptr_t>(address);
    const auto end = cursor + length;
    while (cursor < end)
    {
        reg(0xE000EF5C) = static_cast<std::uint32_t>(cursor);
        cursor += k_cache_line;
    }
    dsb();
    isb();
}

std::uint32_t g_cycle_high = 0;
std::uint32_t g_cycle_last = 0;

} // namespace

void board_init()
{
    clocks();
    led_init();
    usart_init();
    dwt_init();
    dma_clock();
    reg(0xE000ED0C) = (0x05FAU << 16) | (3U << 8);
    nvic_enable(54, 2);
    nvic_enable(55, 1);
}

void uart_write(const char* text)
{
    while (*text != '\0')
    {
        std::uint32_t spins = 100000;
        while ((reg(k_usart1 + 0x1C) & (1U << 7)) == 0 && spins != 0)
        {
            --spins;
        }
        reg(k_usart1 + 0x28) = static_cast<std::uint8_t>(*text);
        ++text;
    }
}

void uart_u32(std::uint32_t value)
{
    char digits[10];
    std::uint32_t count = 0;
    do
    {
        digits[count] = static_cast<char>('0' + (value % 10U));
        value /= 10U;
        ++count;
    } while (value != 0 && count < 10);
    char text[11];
    std::uint32_t out = 0;
    while (count != 0)
    {
        --count;
        text[out] = digits[count];
        ++out;
    }
    text[out] = '\0';
    uart_write(text);
}

void led_toggle()
{
    const std::uint32_t odr = reg(k_gpioh + 0x14);
    if ((odr & (1U << 7)) != 0)
    {
        reg(k_gpioh + 0x18) = 1U << (7 + 16);
    }
    else
    {
        reg(k_gpioh + 0x18) = 1U << 7;
    }
}

std::uint32_t cycles()
{
    return reg(0xE0001004);
}

std::uint64_t cycles64()
{
    const std::uint32_t now = cycles();
    if (now < g_cycle_last)
    {
        ++g_cycle_high;
    }
    g_cycle_last = now;
    return (static_cast<std::uint64_t>(g_cycle_high) << 32) | now;
}

void delay_cycles(std::uint32_t count)
{
    const std::uint32_t start = cycles();
    while ((cycles() - start) < count)
    {
    }
}

ouroboros::cache_ops cache()
{
    ouroboros::cache_ops ops{};
    ops.clean = &cache_clean;
    ops.invalidate = &cache_invalidate;
    ops.context = nullptr;
    ops.line_bytes = k_cache_line;
    return ops;
}

bool dma_idle()
{
    return (reg(stream_base(0)) & 1U) == 0 && (reg(stream_base(1)) & 1U) == 0;
}

std::uint32_t dma_flags()
{
    return g_dma_flags;
}

bool dma_m2m(const void* source, void* destination, std::uint32_t bytes)
{
    if (bytes == 0 || (bytes & 3U) != 0 || source == nullptr || destination == nullptr)
    {
        return false;
    }
    const std::uint32_t base = stream_base(0);
    reg(base) &= ~1U;
    std::uint32_t spins = 1000;
    while ((reg(base) & 1U) != 0 && spins != 0)
    {
        --spins;
    }
    reg(k_dma1 + 0x08) = (1U << 0) | (1U << 2) | (1U << 3) | (1U << 4) | (1U << 5);
    reg(base + 0x14) = (1U << 2) | 3U;
    reg(base + 0x04) = bytes / 4U;
    reg(base + 0x08) = reinterpret_cast<std::uint32_t>(source);
    reg(base + 0x0C) = reinterpret_cast<std::uint32_t>(destination);
    dmb();
    reg(base) = (2U << 6) | (1U << 9) | (1U << 10) | (2U << 11) | (2U << 13) | (1U << 16) | 1U;
    return wait_stream(0, 1U << 5, 1U << 3);
}

__attribute__((section(".dma_axi"), aligned(32))) unsigned char g_uart_dma[64];

bool usart_dma_tx(const void* source, std::uint32_t bytes)
{
    if (bytes == 0 || bytes > sizeof(g_uart_dma) || source == nullptr)
    {
        return false;
    }
    const auto* in = static_cast<const unsigned char*>(source);
    for (std::uint32_t index = 0; index < bytes; ++index)
    {
        g_uart_dma[index] = in[index];
    }
    cache_clean(g_uart_dma, bytes, nullptr);
    const std::uint32_t base = stream_base(1);
    reg(base) &= ~1U;
    std::uint32_t spins = 1000;
    while ((reg(base) & 1U) != 0 && spins != 0)
    {
        --spins;
    }
    reg(k_dma1 + 0x08) = (1U << 6) | (1U << 8) | (1U << 9) | (1U << 10) | (1U << 11);
    reg(k_dmamux + 0x04) = 42U;
    reg(base + 0x14) = 0;
    reg(base + 0x04) = bytes;
    reg(base + 0x08) = k_usart1 + 0x28;
    reg(base + 0x0C) = reinterpret_cast<std::uint32_t>(g_uart_dma);
    reg(k_usart1 + 0x08) |= (1U << 7);
    dmb();
    reg(base) = (1U << 6) | (1U << 10) | (1U << 16) | 1U;
    const bool done = wait_stream(1, 1U << 11, 1U << 9);
    spins = 100000;
    while ((reg(k_usart1 + 0x1C) & (1U << 6)) == 0 && spins != 0)
    {
        --spins;
    }
    reg(k_usart1 + 0x08) &= ~(1U << 7);
    return done && spins != 0;
}

void timers_stop()
{
    reg(k_tim6) = 0;
    reg(k_tim7) = 0;
    reg(k_tim6 + 0x10) = 0;
    reg(k_tim7 + 0x10) = 0;
    reg(0xE000E284) = (1U << 22) | (1U << 23);
}

void timer_start(std::uint32_t base, std::uint32_t arr)
{
    reg(k_rcc + 0xE8) |= (1U << 4) | (1U << 5);
    reg(base) = 0;
    reg(base + 0x28) = 199U;
    reg(base + 0x2C) = arr;
    reg(base + 0x0C) = 1U;
    reg(base + 0x14) = 1U;
    reg(base) = 1U;
}

void timer6_start(std::uint32_t arr)
{
    timer_start(k_tim6, arr);
}

void timer7_start(std::uint32_t arr)
{
    timer_start(k_tim7, arr);
}

extern "C" std::uint32_t _sstack;
extern "C" std::uint32_t _estack;

std::uint32_t stack_used_bytes()
{
    auto* cursor = &_sstack;
    while (cursor < &_estack && *cursor == 0xA5A5A5A5U)
    {
        ++cursor;
    }
    const auto unused = static_cast<std::uint32_t>(cursor - &_sstack) * 4U;
    const auto total = static_cast<std::uint32_t>(&_estack - &_sstack) * 4U;
    return total - unused;
}

std::uint32_t stack_size_bytes()
{
    return static_cast<std::uint32_t>(&_estack - &_sstack) * 4U;
}

std::uint32_t chip_id()
{
    return reg(k_dbgmcu);
}

std::uint32_t cache_line_bytes()
{
    reg(0xE000ED84) = 0;
    dsb();
    const std::uint32_t ccsidr = reg(0xE000ED80);
    const std::uint32_t line = (ccsidr & 7U) + 4U;
    return 1U << line;
}

void irq_mask_enter()
{
    __asm volatile("cpsid i" ::: "memory");
}

void irq_mask_leave()
{
    __asm volatile("cpsie i" ::: "memory");
}

} // namespace h743

extern "C" void (*_init_array_start[])();
extern "C" void (*_init_array_end[])();

extern "C" void init_array()
{
    std::size_t index = 0;
    const std::size_t count =
        static_cast<std::size_t>(_init_array_end - _init_array_start);
    while (index < count)
    {
        _init_array_start[index]();
        ++index;
    }
}

extern "C"
{

void* memcpy(void* destination, const void* source, std::size_t length)
    __attribute__((optimize("no-tree-loop-distribute-patterns")));
void* memset(void* destination, int value, std::size_t length)
    __attribute__((optimize("no-tree-loop-distribute-patterns")));

void* memcpy(void* destination, const void* source, std::size_t length)
{
    auto* out = static_cast<unsigned char*>(destination);
    const auto* in = static_cast<const unsigned char*>(source);
    for (std::size_t index = 0; index < length; ++index)
    {
        out[index] = in[index];
    }
    return destination;
}

void* memset(void* destination, int value, std::size_t length)
{
    auto* out = static_cast<unsigned char*>(destination);
    for (std::size_t index = 0; index < length; ++index)
    {
        out[index] = static_cast<unsigned char>(value);
    }
    return destination;
}

void* memmove(void* destination, const void* source, std::size_t length)
{
    auto* out = static_cast<unsigned char*>(destination);
    const auto* in = static_cast<const unsigned char*>(source);
    if (out <= in)
    {
        return memcpy(destination, source, length);
    }
    for (std::size_t index = length; index != 0; --index)
    {
        out[index - 1] = in[index - 1];
    }
    return destination;
}

} // extern "C"
