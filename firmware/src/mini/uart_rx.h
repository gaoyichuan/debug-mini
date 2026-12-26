#pragma once
#include <stdint.h>
#include <stdbool.h>

/* Poll at least once per DMA ring revolution. */
#define UART_RX_RING 8192u
#define UART_RX_MASK (UART_RX_RING - 1u)
#define UART_RX_RETRY_ROOM 64u

struct uart_rx_queue {
    uint32_t cursor, queued;
};

static inline uint32_t uart_rx_advance(struct uart_rx_queue *q, uint32_t pos)
{
    uint32_t n = q->queued + ((pos - q->cursor) & UART_RX_MASK);
    q->cursor = pos;
    q->queued = n > UART_RX_RING ? UART_RX_RING : n;
    return n - q->queued;
}

/* Check for DMA overwrite after copying and reserve room for a retry. */
static inline bool uart_rx_validate(struct uart_rx_queue *q, uint32_t after, uint32_t *lost)
{
    uint32_t overwritten = uart_rx_advance(q, after);
    if (!overwritten) return true;
    *lost += overwritten + UART_RX_RETRY_ROOM;
    q->queued -= UART_RX_RETRY_ROOM;
    return false;
}

struct uart_reader {
    bool present;
    uint32_t last_ms;
};

/* CDC notification polling keeps the RX queue active during throttling. */
static inline bool uart_reader_expired(const struct uart_reader *r, uint32_t ms, bool high_speed)
{
    return r->present && ms - r->last_ms >= (high_speed ? 8u : 32u);
}

/* A repeated line clear or an overflow signals a Linux HUPCL cleanup. */
static inline bool uart_hangup_hint(unsigned old, unsigned next, bool overflowed)
{
    return !next && (!old || overflowed);
}
