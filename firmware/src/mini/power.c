#include <string.h>
#include "mini.h"
#include "power.h"
#include "hpm_gptmr_drv.h"

#define PWM_CH 2
#define TICK_CH 3
#define TICKS_PER_MS 80000U
#define SW_STABLE_MS 24U
#define FB_SETTLE_MS 60U
#define DISCHARGE_MS 500U
#define STEP_MV 20
#define STEP_MS 2U

enum power_state { OFF, WAIT_DISCHARGE, SETTLE_PWM, OUTPUT };
static volatile enum power_state state;
static volatile enum power_fault fault;
static volatile uint32_t tick, start_tick, last_sample, next_update;
static volatile uint16_t target_mv, reference_mv, last_mv, peak_mv, trip_mv;
static volatile uint32_t compare, startup_bias;
static volatile uint8_t candidate, stable = 3, streak;
static volatile bool timer_ok, startup_done, sample_ok, warning, cancel_edge;

static unsigned pins(void)
{
    return (~HPM_GPIO0->DI[1].VALUE >> 8) & 3U;
}

static bool switch_ready(void)
{
    return streak == SW_STABLE_MS && candidate == stable && pins() == stable;
}

static bool locked(void)
{
    return fault == PWR_TIMER || fault == PWR_OVERVOLTAGE;
}

static void stop(enum power_fault cause)
{
    mini_vout_disable();
    mini_write(IOC_PAD_PA18, true);
    state = OFF;
    target_mv = reference_mv = compare = startup_bias = 0;
    if (locked()) return;
    fault = cause;
    if (cause) trip_mv = last_mv;
}

static bool ramping(void)
{
    return startup_bias || reference_mv != target_mv;
}

static void request_output(uint16_t mv)
{
    if (state == OUTPUT && mv) {
        if (!ramping()) next_update = tick + STEP_MS;
        target_mv = mv;
        peak_mv = last_mv;
        return;
    }
    stop(PWR_OK);
    if (!mv || locked()) return;
    target_mv = mv;
    peak_mv = trip_mv = 0;
    next_update = tick;
    state = WAIT_DISCHARGE;
}

static void switch_tick(unsigned sw)
{
    if (candidate != sw) {
        candidate = sw;
        streak = 0;
    }
    if (streak == SW_STABLE_MS) return;
    if (++streak < SW_STABLE_MS) return;
    if (stable != sw) {
        stable = sw;
        if (!cancel_edge) request_output(power_fixed_mv(sw));
    }
    cancel_edge = false;
}

SDK_DECLARE_EXT_ISR_M(IRQn_GPIO0_B, mini_alert_isr)
void mini_alert_isr(void)
{
    if (gpio_check_clear_interrupt_flag(HPM_GPIO0, 1, 11) && state != OFF)
        stop(PWR_ALERT);
}

SDK_DECLARE_EXT_ISR_M(IRQn_GPTMR0, mini_cutoff_isr)
void mini_cutoff_isr(void)
{
    if (!gptmr_check_status(HPM_GPTMR0, GPTMR_CH_RLD_STAT_MASK(TICK_CH))) return;
    gptmr_clear_status(HPM_GPTMR0, GPTMR_CH_RLD_STAT_MASK(TICK_CH));
    if (++tick == 100) startup_done = true;
    switch_tick(pins());
    if (fault) mini_write(IOC_PAD_PA18, (tick & 128) != 0);
    if (state == OFF) return;
    if (!mini_read(IOC_PAD_PB11)) stop(PWR_ALERT);
    else if (state >= SETTLE_PWM && tick - last_sample > 20) stop(PWR_MONITOR);
}

static bool setup_timer(void)
{
    clock_add_to_group(clock_gptmr0, 0);
    clock_set_source_divider(clock_gptmr0, clk_src_pll0_clk2, 5);
    if (clock_get_frequency(clock_gptmr0) != TICKS_PER_MS * 1000U) return false;
    gptmr_channel_config_t cfg;
    gptmr_channel_get_default_config(HPM_GPTMR0, &cfg);
    cfg.reload = PWM_PERIOD;
    cfg.cmp_initial_polarity_high = true;
    cfg.cmp[0] = power_compare(1800);
    cfg.cmp[1] = PWM_PERIOD;
    if (gptmr_channel_config(HPM_GPTMR0, PWM_CH, &cfg, true) != status_success) return false;
    gptmr_channel_get_default_config(HPM_GPTMR0, &cfg);
    cfg.reload = TICKS_PER_MS;
    cfg.enable_cmp_output = false;
    return gptmr_channel_config(HPM_GPTMR0, TICK_CH, &cfg, true) == status_success;
}

void power_init(void)
{
    stop(PWR_OK);
    timer_ok = setup_timer();
    if (!timer_ok) {
        stop(PWR_TIMER);
        return;
    }
    gpio_config_pin_interrupt(HPM_GPIO0, 1, 11, gpio_interrupt_trigger_edge_falling);
    gpio_clear_pin_interrupt_flag(HPM_GPIO0, 1, 11);
    gpio_enable_pin_interrupt(HPM_GPIO0, 1, 11);
    intc_m_enable_irq_with_priority(IRQn_GPIO0_B, 4);
    gptmr_enable_irq(HPM_GPTMR0, GPTMR_CH_RLD_IRQ_MASK(TICK_CH));
    intc_m_enable_irq_with_priority(IRQn_GPTMR0, 3);
}

void power_off(void)
{
    uint32_t irq = disable_global_irq(CSR_MSTATUS_MIE_MASK);
    cancel_edge = !switch_ready();
    stop(PWR_OK);
    restore_global_irq(irq);
}

bool power_on(uint32_t mv, uint32_t sw)
{
    uint32_t irq = disable_global_irq(CSR_MSTATUS_MIE_MASK);
    bool ok = sw == stable && switch_ready() && power_voltage_valid(sw, mv) &&
              timer_ok && startup_done && !locked() && sample_ok && tick - last_sample <= 15 &&
              mini_read(IOC_PAD_PB11) && (state != OFF || last_mv <= VOUT_START_MV);
    if (ok && target_mv != mv) request_output(mv);
    restore_global_irq(irq);
    return ok;
}

static void start_output(uint16_t mv)
{
    if (!startup_done || !switch_ready()) return;
    if (mv > VOUT_START_MV) {
        /* Keep feedback low while the output capacitor discharges. */
        next_update = tick + DISCHARGE_MS;
        if (state == SETTLE_PWM) {
            mini_vout_disable();
            compare = startup_bias = 0;
            state = WAIT_DISCHARGE;
        }
        return;
    }
    if ((int32_t)(tick - next_update) < 0) return;
    if (state == WAIT_DISCHARGE) {
        reference_mv = target_mv > 3300 ? 3300 : target_mv;
        /* A higher duty lowers the initial output voltage. */
        startup_bias = PWM_TRIM_LIMIT;
        compare = power_compare(reference_mv) + startup_bias;
        gptmr_update_cmp(HPM_GPTMR0, PWM_CH, 0, compare);
        HPM_IOC->PAD[IOC_PAD_PB10].FUNC_CTL = IOC_PB10_FUNC_CTL_GPTMR0_COMP_2;
        next_update = tick + FB_SETTLE_MS;
        state = SETTLE_PWM;
    } else {
        mini_write(IOC_PAD_PB07, true);
        mini_write(IOC_PAD_PA18, false);
        state = OUTPUT;
        start_tick = tick;
        next_update = tick + 30;
    }
}

static void regulate(uint16_t mv)
{
    if (mv > peak_mv) peak_mv = mv;
    int error = (int)mv - reference_mv;
    if (mv > 5180 || error > 180) {
        stop(PWR_OVERVOLTAGE);
    } else if (tick - start_tick >= 100 && error < -500) {
        stop(PWR_UNDERVOLTAGE);
    } else if ((int32_t)(tick - next_update) >= 0) {
        if (ramping()) {
            if (startup_bias) {
                startup_bias = startup_bias > PWM_TRIM_STEP ? startup_bias - PWM_TRIM_STEP : 0;
                compare = power_compare(reference_mv) + startup_bias;
            } else {
                /* Carry the current trim through each voltage step. */
                int step = (int)target_mv - reference_mv;
                if (step > STEP_MV) step = STEP_MV;
                if (step < -STEP_MV) step = -STEP_MV;
                uint32_t prev = power_compare(reference_mv);
                reference_mv += step;
                compare = compare + power_compare(reference_mv) - prev;
            }
            next_update = tick + (ramping() ? STEP_MS : 30);
        } else {
            compare = power_trim(power_compare(target_mv), compare, error);
            next_update = tick + 20;
        }
        gptmr_update_cmp(HPM_GPTMR0, PWM_CH, 0, compare);
    }
}

void power_sample(bool valid, uint16_t mv, int16_t shunt)
{
    uint32_t irq = disable_global_irq(CSR_MSTATUS_MIE_MASK);
    int magnitude = shunt < 0 ? -(int)shunt : shunt;
    warning = valid && magnitude >= INA_WARN;
    sample_ok = valid && magnitude < INA_LIMIT;
    if (valid) {
        last_sample = tick;
        last_mv = mv;
    }
    if (state != OFF) {
        if (!valid) stop(PWR_MONITOR);
        else if (magnitude >= INA_LIMIT) stop(PWR_CURRENT);
        else if (!mini_read(IOC_PAD_PB11)) stop(PWR_ALERT);
        else if (state == OUTPUT) regulate(mv);
        else start_output(mv);
    }
    restore_global_irq(irq);
}

bool power_active(void) { return state != OFF; }

uint32_t power_flags(void)
{
    bool armed = state == SETTLE_PWM || state == OUTPUT;
    bool ramp = armed && ramping();
    return (armed << 10) | (timer_ok << 11) | (warning << 12) | (armed << 13) |
           ((state == WAIT_DISCHARGE) << 14) | (ramp << 15) | (fault << 16);
}

uint32_t power_details(void) { return ((uint32_t)target_mv << 19) | (compare << 7); }

void power_diag(uint8_t *data)
{
    uint32_t a[] = {tick, start_tick, last_sample, last_mv, peak_mv, trip_mv, fault, compare};
    memcpy(data, a, sizeof a);
}
