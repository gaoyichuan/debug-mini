#pragma once
#include <stdbool.h>
#include <stdint.h>

struct mini_uart_rate {
    uint32_t baud;
    uint16_t pll_mhz;
    uint8_t divider;
};

static inline const struct mini_uart_rate *mini_rate(uint32_t baud)
{
    static const struct mini_uart_rate table[] = {
        {4000000, 960, 10}, {5000000, 400, 4}, {6000000, 960, 10},
        {6250000, 400, 4}, {7500000, 960, 16}, {8000000, 960, 10},
        {9600000, 960, 10}, {10000000, 400, 4}, {12000000, 960, 10},
        {12500000, 400, 4},
    };
    for (unsigned i = 0; i < sizeof(table) / sizeof(table[0]); ++i)
        if (table[i].baud == baud) return &table[i];
    return 0;
}

static inline uint32_t mini_rate_clock(const struct mini_uart_rate *rate)
{
    return rate ? (uint32_t)rate->pll_mhz * 1000000U / rate->divider : 24000000U;
}

static inline bool mini_rate_allowed(uint32_t baud, bool rs485)
{
    if (baud <= 3000000U) return baud >= 1200;
    return !rs485 && mini_rate(baud);
}
