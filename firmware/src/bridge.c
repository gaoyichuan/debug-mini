#include "bridge.h"
#include <string.h>

/* gs_usb fields use little-endian byte order. */
static uint32_t le32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put(uint8_t *p, uint32_t x)
{
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (uint8_t)(x >> (8 * i));
}

static void words(uint8_t *p, const uint32_t *v, unsigned n)
{
    for (unsigned i = 0; i < n; ++i)
        put(p + i * 4, v[i]);
}

size_t payload_size(const struct message *m)
{
    static const uint8_t sizes[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 20, 24, 32, 48, 64};
    if ((m->id & ID_RTR) || m->dlc > 15) return 0;
    if (!(m->flags & FLAG_FD) && m->dlc > 8) return 8;
    return sizes[m->dlc];
}

void bridge_init(struct bridge *b, uint32_t clock)
{
    memset(b, 0, sizeof *b);
    b->clock = clock;
    b->state = STOPPED;
}

void bridge_reset(struct bridge *b)
{
    if (b->running) can_stop();
    b->stats.unknown += b->waiting;
    b->generation++;
    b->running = b->error_ready = b->overflow = false;
    b->fault = NO_FAULT;
    b->state = STOPPED;
    b->rec = b->tec = 0;
    b->mode = b->head = b->used = b->waiting = b->first = b->count = 0;
    /* Keep timing for MODE RESET/START. A USB bus reset clears it separately. */
}

/* Explicit limits include the SDK's TDC restriction and nominal seg2 >= 2. */
static const uint32_t nominal[] = {2, 255, 2, 128, 128, 1, 512, 1};
static const uint32_t data_phase[] = {1, 31, 2, 16, 16, 1, 2, 1};

static bool timing_set(struct bridge *b, const uint8_t *p, bool fd)
{
    const uint32_t *lim = fd ? data_phase : nominal;
    uint32_t prop = le32(p), phase1 = le32(p + 4), seg2 = le32(p + 8);
    uint32_t sjw = le32(p + 12), brp = le32(p + 16);
    if (prop > lim[1] || phase1 > lim[1]) return false;
    uint32_t seg1 = prop + phase1;
    if (seg1 < lim[0] || seg1 > lim[1] || seg2 < lim[2] || seg2 > lim[3] || !sjw || sjw > seg2 ||
        sjw > seg1 || !brp || brp > lim[6])
        return false;
    uint32_t tq = 1 + seg1 + seg2;
    if (tq < 8 || (uint64_t)tq * brp * (fd ? 8000000 : 1000000) < b->clock) return false;
    struct timing *t = fd ? &b->data : &b->nom;
    *t = (struct timing){brp, seg1, seg2, sjw};
    return true;
}

static int mode_set(struct bridge *b, uint32_t cmd, uint32_t flags)
{
    if (cmd == 0) {
        bridge_reset(b);
        return 0;
    }
    if (cmd != 1 || b->running || b->fault || !b->clock || !b->nom.brp || ((flags & GS_FD) && !b->data.brp) ||
        (flags & ~(GS_LISTEN | GS_LOOP | GS_FD)) || ((flags & GS_LISTEN) && (flags & GS_LOOP)))
        return -1;
    b->mode = flags;
    if (!can_start(b)) {
        can_stop();
        b->mode = 0;
        return -1;
    }
    /* Allow two stuffed frames at the nominal rate, including FD with BRS off. */
    uint32_t bit_clocks = (1U + b->nom.seg1 + b->nom.seg2) * b->nom.brp;
    uint32_t bits = (flags & GS_FD) ? 800U : 160U;
    uint32_t window = (2000ULL * bits * bit_clocks + b->clock - 1) / b->clock;
    b->tx_timeout_ms = window > TX_MIN_TIMEOUT_MS ? window : TX_MIN_TIMEOUT_MS;
    b->state = ACTIVE;
    b->running = true;
    return 0;
}

int bridge_control(struct bridge *b, uint8_t type, uint8_t req, uint16_t value, uint16_t index, uint8_t *p,
                   uint16_t len)
{
    if (index || !p) return -1;
    if (req == 0 || req == 5) {
        if (value > 1) return -1; /* Linux probes with wValue=1 */
    } else if (value)
        return -1;
    if (type == 0x41) {
        if (req == 0 && len == 4 && le32(p) == 0xbeef) return 0;
        if (req == 2 && len == 8) return mode_set(b, le32(p), le32(p + 4));
        if ((req == 1 || req == 10) && len == 20 && !b->running && !b->fault)
            return timing_set(b, p, req == 10) ? 0 : -1;
        return -1;
    }
    if (type != 0xc1) return -1;
    if (req == 5 && len == 12) {
        words(p, (uint32_t[]){0, 2, 1}, 3); /* icount=0, one channel */
    } else if ((req == 4 && len == 40) || (req == 11 && len == 72)) {
        uint32_t features = GS_LISTEN | GS_LOOP | GS_FD | (1u << 10) | (1u << 13);
        put(p, features);
        put(p + 4, b->clock);
        words(p + 8, nominal, 8);
        if (req == 11) words(p + 40, data_phase, 8);
    } else if (req == 14 && len == 12) {
        words(p, (uint32_t[]){b->state == REJOINING ? BUS_OFF : b->state, b->rec, b->tec}, 3);
    } else if (req == 0x30 && len == DIAG_BYTES) {
        const struct counters *s = &b->stats;
        words(p,
              (uint32_t[]){1, b->generation, b->fault, 1, b->used, s->sent, s->completed, s->echoed,
                           s->received, s->sw_drop, s->hw_overrun, s->rejected, s->unknown, s->usb_errors,
                           s->faults, s->high_water},
              16);
    } else
        return -1;
    return len;
}

bool bridge_ready(const struct bridge *b)
{
    return b->running && b->state != REJOINING && !(b->mode & GS_LISTEN) && b->used < TX_DEPTH;
}

bool bridge_out(struct bridge *b, const uint8_t *p, size_t n, uint32_t now)
{
    if (!bridge_ready(b)) return false;
    if (n != 20 && n != GS_MAX_FRAME) goto reject;
    uint8_t flags = p[10];
    uint32_t id = le32(p + 4);
    if (p[9] || p[11] || p[8] > 15 || (id & ID_ERR) || (!(id & ID_EXT) && (id & 0x1ffff800u)) ||
        (flags & ~(FLAG_FD | FLAG_BRS | FLAG_ESI)))
        goto reject;
    if (flags & FLAG_FD) {
        if (!(b->mode & GS_FD) || n != GS_MAX_FRAME || (id & ID_RTR)) goto reject;
    } else if (flags || (n == GS_MAX_FRAME && !(b->mode & GS_FD)))
        goto reject;

    unsigned i = (b->head + b->used) % TX_DEPTH;
    struct message *m = &b->tx[i].msg;
    *m = (struct message){.cookie = le32(p), .id = id, .dlc = p[8], .flags = flags};
    memcpy(m->data, p + 12, payload_size(m));
    b->tx[i].marker = b->marker++;
    b->tx[i].done = false;
    if (!can_submit(m, b->tx[i].marker)) {
        bridge_fail(b, TX_FAILED);
        return false;
    }
    if (!b->waiting) b->tx_progress = now;
    ++b->stats.sent;
    ++b->used;
    ++b->waiting;
    return true;
reject:
    ++b->stats.rejected;
    return false;
}

/* Strict FIFO submission and completion. An out-of-order event is a fault. */
void bridge_complete(struct bridge *b, uint8_t marker, uint32_t now)
{
    if (!b->running) return;
    unsigned i = (b->head + b->used - b->waiting) % TX_DEPTH;
    if (!b->waiting || b->tx[i].marker != marker) {
        bridge_fail(b, BAD_EVENT);
        return;
    }
    b->tx_progress = now;
    b->tx[i].done = true;
    --b->waiting;
    ++b->stats.completed;
}

void bridge_rx(struct bridge *b, const struct message *m)
{
    if (!b->running) return;
    ++b->stats.received;
    if (b->count == RX_DEPTH) {
        ++b->stats.sw_drop;
        b->overflow = true;
        return;
    }
    unsigned i = (b->first + b->count++) % RX_DEPTH;
    b->rx[i] = *m;
    b->rx[i].cookie = UINT32_MAX;
    if (b->count > b->stats.high_water) b->stats.high_water = b->count;
}

static void error_frame(struct bridge *b, uint32_t code, uint8_t ctrl)
{
    /* Linux CAN_ERR_CNT, data[6:7] = TEC, REC. Keep latest state separately. */
    b->error = (struct message){.cookie = UINT32_MAX, .id = ID_ERR | 0x200u | code, .dlc = 8};
    b->error.data[1] = ctrl;
    b->error.data[6] = b->tec;
    b->error.data[7] = b->rec;
    b->error_ready = true;
}

void bridge_fail(struct bridge *b, enum fault fault)
{
    if (!b->running) return;
    can_stop();
    b->running = false;
    b->fault = fault;
    ++b->stats.faults;
    b->stats.unknown += b->waiting;
    b->used -= b->waiting;
    b->waiting = 0;
    b->state = fault == OFF_BUS ? BUS_OFF : STOPPED;
    error_frame(b, fault == OFF_BUS ? 0x40 : fault == TIMEOUT ? 1 : 0x04, 0);
}

void bridge_status(struct bridge *b, enum bus_state state, uint8_t rec, uint8_t tec)
{
    if (!b->running) return;
    b->rec = rec;
    b->tec = tec;
    if (state == BUS_OFF) {
        bridge_fail(b, OFF_BUS);
        return;
    }
    if (state == REJOINING || (b->state == REJOINING && state == ACTIVE)) {
        b->state = state;
        return;
    }
    if (state == b->state) return;
    b->state = state;
    bool tx = tec >= rec;
    uint8_t ctrl = state == WARNING ? (tx ? 8 : 4) : state == PASSIVE ? (tx ? 32 : 16) : 64;
    error_frame(b, 4, ctrl);
}

void bridge_tick(struct bridge *b, uint32_t now)
{
    if (b->waiting && now - b->tx_progress >= b->tx_timeout_ms) bridge_fail(b, TIMEOUT);
}

/* The USB port takes ownership of a private DMA copy before releasing the slot. */
size_t bridge_in(struct bridge *b, uint8_t *p)
{
    const struct message *m = NULL;
    if (b->error_ready) {
        m = &b->error;
        b->error_ready = false;
    }
    while (!m && b->used && b->tx[b->head].done) {
        const struct message *item = &b->tx[b->head].msg;
        b->head = (b->head + 1) % TX_DEPTH;
        --b->used;
        if (item->cookie != UINT32_MAX) {
            m = item;
            ++b->stats.echoed;
        }
    }
    if (!m && b->count) {
        m = &b->rx[b->first];
        b->first = (b->first + 1) % RX_DEPTH;
        --b->count;
    }
    if (!m) return 0;
    size_t n = (m->flags & FLAG_FD) ? GS_MAX_FRAME : 20;
    memset(p, 0, n);
    put(p, m->cookie);
    put(p + 4, m->id);
    p[8] = m->dlc;
    p[10] = m->flags | (b->overflow ? FLAG_OVERRUN : 0);
    b->overflow = false;
    memcpy(p + 12, m->data, payload_size(m));
    return n;
}
