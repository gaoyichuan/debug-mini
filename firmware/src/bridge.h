#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GS_LISTEN 1u
#define GS_LOOP 2u
#define GS_FD (1u << 8)
#define FLAG_OVERRUN 1u
#define FLAG_FD 2u
#define FLAG_BRS 4u
#define FLAG_ESI 8u
#define ID_EXT (1u << 31)
#define ID_RTR (1u << 30)
#define ID_ERR (1u << 29)
#define TX_DEPTH 16u
#define RX_DEPTH 256u
#define TX_MIN_TIMEOUT_MS 250u
#define DIAG_BYTES 64u
#define GS_MAX_FRAME 76u

/* REJOINING is internal. Report BUS_OFF until MCAN has observed 129 idle sequences. */
enum bus_state { ACTIVE, WARNING, PASSIVE, BUS_OFF, STOPPED, REJOINING };
enum fault { NO_FAULT, TIMEOUT, OFF_BUS, BAD_EVENT, EVENT_LOST, USB_FAILED, TX_FAILED };
struct timing {
    uint16_t brp, seg1, seg2, sjw;
};
struct message {
    uint32_t cookie, id;
    uint8_t dlc, flags, data[64];
};
struct counters {
    uint32_t sent, completed, echoed, received, sw_drop, hw_overrun, rejected, unknown, usb_errors, faults,
        high_water;
};
struct bridge {
    uint32_t clock, mode, generation;
    uint32_t tx_progress, tx_timeout_ms;
    struct timing nom, data;
    bool running, overflow, error_ready;
    enum bus_state state;
    enum fault fault;
    uint8_t rec, tec, marker;
    struct counters stats;
    struct {
        struct message msg;
        uint8_t marker;
        bool done;
    } tx[TX_DEPTH];
    unsigned head, used, waiting;
    struct message rx[RX_DEPTH], error;
    unsigned first, count;
};

/* Single owner. Serialize endpoint callbacks with the polling loop. */
bool can_start(const struct bridge *b);
void can_stop(void);
bool can_submit(const struct message *m, uint8_t marker);

void bridge_init(struct bridge *b, uint32_t clock);
void bridge_reset(struct bridge *b);
int bridge_control(struct bridge *b, uint8_t type, uint8_t req, uint16_t value, uint16_t index, uint8_t *data,
                   uint16_t len);
bool bridge_ready(const struct bridge *b);
bool bridge_out(struct bridge *b, const uint8_t *packet, size_t n, uint32_t now);
void bridge_complete(struct bridge *b, uint8_t marker, uint32_t now);
void bridge_rx(struct bridge *b, const struct message *m);
void bridge_status(struct bridge *b, enum bus_state state, uint8_t rec, uint8_t tec);
void bridge_fail(struct bridge *b, enum fault fault);
void bridge_tick(struct bridge *b, uint32_t now);
size_t bridge_in(struct bridge *b, uint8_t *packet);
size_t payload_size(const struct message *m);
