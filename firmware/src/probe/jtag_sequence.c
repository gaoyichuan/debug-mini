/* SPDX-License-Identifier: Apache-2.0
 * Debug Mini JTAG sequences at 480 MHz.
 */
#include "DAP_config.h"
#include "DAP.h"
#include "jtag_pacing.h"

_Static_assert(CPU_CLOCK == 480000000U, "JTAG timing requires 480 MHz");

extern void dm_reference_jtag_sequence(uint32_t info, const uint8_t *tdi, uint8_t *tdo);
static struct dm_tap tap;

static uint8_t jtag_profile;

void dm_jtag_clock(uint32_t hz)
{
    jtag_profile = hz >= 40000000U ? 40 : hz >= 32000000U ? 32 : hz >= 24000000U ? 24 : 0;
}

void dm_jtag_reset_observer(void)
{
    tap = (struct dm_tap){0};
}

/* Clear captured bits when the port closes during a sequence. */
static inline bool inactive(uint32_t info, uint8_t *tdo)
{
    if (dm_port_live && dm_online) return false;
    unsigned n = info & JTAG_SEQUENCE_TCK;
    if (info & JTAG_SEQUENCE_TDO)
        memset(tdo, 0, n ? (n + 7U) / 8U : 8U);
    return true;
}

/* Pad each TCK half-cycle in instructions and sample TDO during high. */
#define PAD(n) __asm volatile (".rept %0\n nop\n .endr" :: "i"(n) : "memory")

__STATIC_FORCEINLINE void shift(uint32_t info, const uint8_t *tdi, uint8_t *tdo,
                                unsigned low, unsigned high)
{
    unsigned count = info & JTAG_SEQUENCE_TCK;
    if (!count)
        count = 64;
    while (count) {
        unsigned n = count >= 8 ? 8 : count;
        uint32_t in = *tdi++, out = 0;
        for (unsigned j = 0; j < n; ++j) {
            uint32_t mask = (in & 1U) ? DTDI : 0U;
            FOUT.CLEAR = DCLK;
            FOUT.SET = mask;
            FOUT.CLEAR = mask ^ DTDI;
            PAD(low);
            FOUT.SET = DCLK;
            PAD(high);
            uint32_t pins = FREAD;
            out |= ((pins & DTDO) != 0U) << j;
            in >>= 1;
        }
        if (info & JTAG_SEQUENCE_TDO)
            *tdo++ = (uint8_t)out;
        count -= n;
    }
}

/* Copied at startup from XPI by the SDK's .fast section loader. */
__attribute__((section(".fast.jtag"), aligned(16), noinline))
void JTAG_Sequence(uint32_t info, const uint8_t *tdi, uint8_t *tdo)
{
    const unsigned profile = jtag_profile;
    if (inactive(info, tdo)) return;
    unsigned count = info & JTAG_SEQUENCE_TCK;
    enum dm_tap_wait wait = dm_observe_tap(&tap, (info & JTAG_SEQUENCE_TMS) != 0,
                                           tdi, count ? count : 64);
    if (!profile) {
        dm_reference_jtag_sequence(info, tdi, tdo);
        return;
    }

    /* Service peripherals between spans of up to 64 clocks. */
    dm_yield(dm_cycles());
    if (inactive(info, tdo)) return;
    if (info & JTAG_SEQUENCE_TMS)
        PIN_SWDIO_TMS_SET();
    else
        PIN_SWDIO_TMS_CLR();

    switch (profile) {
    case 40: shift(info, tdi, tdo, 22, 10); break;
    case 32: shift(info, tdi, tdo, 28, 14); break;
    default: shift(info, tdi, tdo, 34, 18); break;
    }
    /* Allow the target to complete abstract commands. */
    if (wait == JT_COMMAND)
        dm_pin_delay(CPU_CLOCK / 1000000U * 15U);
    else if (wait == JT_DATA0)
        dm_pin_delay(profile == 40 ? 1920 :
                     profile == 32 ? 1680 : 1440);
}
