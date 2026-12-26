#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Each SET_INTERFACE starts a fresh DAP session. */
enum dm_alt_action { DM_ALT_REJECT, DM_ALT_GET, DM_ALT_SET };
static inline enum dm_alt_action dm_alt_action(uint8_t type, uint8_t request, uint16_t index,
                                               uint16_t value, uint16_t length)
{
    if (index != 1) return DM_ALT_REJECT;
    if (type == 0x81 && request == 10 && value == 0 && length == 1) return DM_ALT_GET;
    if (type == 0x01 && request == 11 && value <= 1 && length == 0) return DM_ALT_SET;
    return DM_ALT_REJECT;
}
