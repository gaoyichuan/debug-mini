/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdint.h>
#include <stdbool.h>

/* Observe 5-bit IR and 7-bit DMI addresses to schedule TCK idle time. */
enum dm_tap_state {
    JT_RESET, JT_IDLE,
    JT_SELECT_DR, JT_CAPTURE_DR, JT_SHIFT_DR, JT_EXIT1_DR, JT_PAUSE_DR, JT_EXIT2_DR, JT_UPDATE_DR,
    JT_SELECT_IR, JT_CAPTURE_IR, JT_SHIFT_IR, JT_EXIT1_IR, JT_PAUSE_IR, JT_EXIT2_IR, JT_UPDATE_IR
};
enum dm_tap_wait { JT_NONE, JT_DATA0, JT_COMMAND };
struct dm_tap {
    uint8_t state;
    uint8_t bits;
    bool dmi;
    uint64_t value;
};

static inline enum dm_tap_wait dm_observe_tap(struct dm_tap *tap, bool tms,
                                             const uint8_t *tdi, unsigned count)
{
    static const uint8_t next[][2] = {
        [JT_RESET]      = {JT_IDLE,       JT_RESET},
        [JT_IDLE]       = {JT_IDLE,       JT_SELECT_DR},
        [JT_SELECT_DR]  = {JT_CAPTURE_DR, JT_SELECT_IR},
        [JT_CAPTURE_DR] = {JT_SHIFT_DR,   JT_EXIT1_DR},
        [JT_SHIFT_DR]   = {JT_SHIFT_DR,   JT_EXIT1_DR},
        [JT_EXIT1_DR]   = {JT_PAUSE_DR,   JT_UPDATE_DR},
        [JT_PAUSE_DR]   = {JT_PAUSE_DR,   JT_EXIT2_DR},
        [JT_EXIT2_DR]   = {JT_SHIFT_DR,   JT_UPDATE_DR},
        [JT_UPDATE_DR]  = {JT_IDLE,       JT_SELECT_DR},
        [JT_SELECT_IR]  = {JT_CAPTURE_IR, JT_RESET},
        [JT_CAPTURE_IR] = {JT_SHIFT_IR,   JT_EXIT1_IR},
        [JT_SHIFT_IR]   = {JT_SHIFT_IR,   JT_EXIT1_IR},
        [JT_EXIT1_IR]   = {JT_PAUSE_IR,   JT_UPDATE_IR},
        [JT_PAUSE_IR]   = {JT_PAUSE_IR,   JT_EXIT2_IR},
        [JT_EXIT2_IR]   = {JT_SHIFT_IR,   JT_UPDATE_IR},
        [JT_UPDATE_IR]  = {JT_IDLE,       JT_SELECT_DR},
    };
    unsigned state = tap->state;
    enum dm_tap_wait wait = JT_NONE;
    for (unsigned i = 0; i < count;) {
        unsigned to = next[state][tms];
        if (state == JT_SHIFT_IR || state == JT_SHIFT_DR) {
            unsigned end = tms ? i + 1 : count;
            /* DMI scans are 41 bits, LSB first. */
            if (tap->bits + end - i > 41 || (state == JT_SHIFT_DR && !tap->dmi)) {
                tap->bits = 42;
                i = end;
            } else {
                while (i < end) {
                    unsigned n = 8 - (i & 7U);
                    if (n > end - i) n = end - i;
                    unsigned v = (tdi[i / 8] >> (i & 7U)) & ((1U << n) - 1U);
                    tap->value |= (uint64_t)v << tap->bits;
                    tap->bits += n;
                    i += n;
                }
            }
        } else if (state == to) {
            break;
        } else {
            if (to == JT_RESET) tap->dmi = false;
            if (to == JT_CAPTURE_IR || to == JT_CAPTURE_DR) {
                tap->bits = 0;
                tap->value = 0;
            }
            if (to == JT_UPDATE_IR)
                tap->dmi = tap->bits == 5 && tap->value == 0x11;
            if (state == JT_UPDATE_DR && tap->dmi && tap->bits == 41) {
                unsigned op = tap->value & 3U;
                unsigned addr = tap->value >> 34;
                if (op == 2 && addr == 0x17) wait = JT_COMMAND;
                if ((op == 1 || op == 2) && addr == 4) wait = JT_DATA0;
            }
            ++i;
        }
        state = to;
    }
    tap->state = state;
    return wait;
}
