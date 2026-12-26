#pragma once
#include <stdbool.h>
#include <stdint.h>
#define PWM_PERIOD 3200U /* 25 kHz at 80 MHz */
#define PWM_TRIM_LIMIT 120
#define PWM_TRIM_STEP 8
#define VOUT_START_MV 150U
#define VOUT_RATED_MA 500
#define INA_UA_PER_COUNT 50 /* R19 = 50 mOhm, 2.5 uV per count */
#define INA_WARN (750000 / INA_UA_PER_COUNT)
#define INA_LIMIT (1000000 / INA_UA_PER_COUNT)

enum power_fault {
    PWR_OK, PWR_ALERT, PWR_OVERVOLTAGE, PWR_MONITOR, PWR_TIMER, PWR_CURRENT, PWR_UNDERVOLTAGE
};

/* Active-low PB08 and PB09 are sampled together. Both high selects ADJ. */
static inline uint32_t power_fixed_mv(unsigned sw)
{
    return sw == 1 ? 5000U : sw == 2 ? 3300U : 0;
}
static inline bool power_voltage_valid(unsigned sw, uint32_t mv)
{
    return mv >= 1800 && mv <= 5000 && (sw == 0 || mv == power_fixed_mv(sw));
}
static inline uint32_t power_compare(uint32_t mv)
{
    /* 0.5 V FB, 100k/12k divider, 22k + 22k + 47k injection. */
    return ((5216U - mv) * PWM_PERIOD + 1830U) / 3659U;
}
static inline uint32_t power_trim(uint32_t nominal, uint32_t compare, int error_mv)
{
    if (error_mv > -3 && error_mv < 3) return compare;
    /* Positive error means output too high. Limit step and total correction. */
    int step = error_mv / 3;
    if (step > PWM_TRIM_STEP) step = PWM_TRIM_STEP;
    if (step < -PWM_TRIM_STEP) step = -PWM_TRIM_STEP;
    int next = (int)compare + step;
    if (next > (int)nominal + PWM_TRIM_LIMIT) next = (int)nominal + PWM_TRIM_LIMIT;
    if (next < (int)nominal - PWM_TRIM_LIMIT) next = (int)nominal - PWM_TRIM_LIMIT;
    return (uint32_t)next;
}
