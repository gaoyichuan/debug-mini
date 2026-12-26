#include <string.h>
#include "mini.h"
#include "power.h"
#include "bridge.h"
#include "DAP_config.h"
#include "DAP.h"
#include "hpm_adc16_drv.h"
#include "hpm_i2c_drv.h"

static bool adc_ok, ina_ok, ina_configured;
static uint16_t vtref, vref, bus_mv, switch_bits;
static int16_t shunt_raw;
static uint8_t dap_valid, uart_valid;
static uint32_t ms, last_ina, tx_end, rx_end, rs_end, can_end, can_count;
static const struct bridge *can;

static bool adc_setup(void)
{
    HPM_IOC->PAD[IOC_PAD_PB00].FUNC_CTL = IOC_PAD_FUNC_CTL_ANALOG_MASK;
    HPM_IOC->PAD[IOC_PAD_PB01].FUNC_CTL = IOC_PAD_FUNC_CTL_ANALOG_MASK;
    clock_set_adc_source(clock_adc0, clk_adc_src_ahb0);
    clock_add_to_group(clock_adc0, 0);
    adc16_config_t cfg = {0};
    adc16_get_default_config(&cfg);
    cfg.res = adc16_res_16_bits;
    cfg.conv_mode = adc16_conv_mode_oneshot;
    cfg.adc_clk_div = adc16_clock_divider_4;
    cfg.wait_dis = true;
    if (adc16_init(HPM_ADC0, &cfg) != status_success) return false;
    adc16_channel_config_t ch = {0};
    adc16_get_channel_default_config(&ch);
    ch.sample_cycle = 240;
    for (unsigned i = 14; i <= 15; ++i) {
        ch.ch = i;
        if (adc16_init_channel(HPM_ADC0, &ch) != status_success) return false;
    }
    adc16_enable_oneshot_mode(HPM_ADC0);
    return true;
}

/* Poll one ADC channel at a time (E00024). */
static void adc_poll(uint32_t now)
{
    static uint32_t started;
    static unsigned channel;
    if (!adc_ok) return;
    if (!channel) {
        if (started == now) return;
        channel = 15;
        started = now;
    }
    uint16_t raw;
    if (adc16_get_oneshot_result(HPM_ADC0, channel, &raw) != status_success) {
        if (now - started > 2) {
            vtref = vref = 0;
            uart_valid = dap_valid = 0;
        }
        return;
    }
    /* 100k / 100k dividers, nominal VANA = 3.33 V */
    uint16_t mv = (raw * 6660U + 32768U) >> 16;
    if (channel == 15) {
        vtref = mv;
        channel = 14;
    } else {
        vref = mv;
        channel = 0;
        if (vtref < 650 || vtref > 3600) dap_valid = 0;
        else if (dap_valid < 4) ++dap_valid;
        if (vref < 1650 || vref > 5500) uart_valid = 0;
        else if (uart_valid < 4) ++uart_valid;
    }
}

static bool ina_read(uint8_t reg, uint16_t *value)
{
    uint8_t b[2];
    if (i2c_master_address_read(HPM_I2C0, 0x40, &reg, 1, b, 2) != status_success) return false;
    *value = ((uint16_t)b[0] << 8) | b[1];
    return true;
}

static bool ina_write(uint8_t reg, uint16_t value)
{
    uint8_t command[] = {reg, value >> 8, value};
    return i2c_master_write(HPM_I2C0, 0x40, command, 3) == status_success;
}

static bool ina_setup(void)
{
    uint16_t man, part, calibration, mask, limit;
    /* Continuous 140 us conversions, active-low transparent shunt alert. */
    return ina_read(0xfe, &man) && man == 0x5449 &&
           ina_read(0xff, &part) && (part >> 4) == 0x226 &&
           ina_write(0, 0x4007) && ina_write(5, 2048) &&
           ina_write(7, INA_LIMIT) && ina_write(6, 0x8000) &&
           ina_read(5, &calibration) && calibration == 2048 &&
           ina_read(7, &limit) && limit == INA_LIMIT &&
           ina_read(6, &mask) && (mask & 0xfc03U) == 0x8000;
}

void mini_init(void)
{
    power_init();
    adc_ok = adc_setup();
    clock_add_to_group(clock_i2c0, 0);
    clock_set_source_divider(clock_i2c0, clk_src_osc24m, 1);
    HPM_IOC->PAD[IOC_PAD_PB02].PAD_CTL = HPM_IOC->PAD[IOC_PAD_PB03].PAD_CTL =
        IOC_PAD_PAD_CTL_OD_MASK | IOC_PAD_PAD_CTL_PE_MASK | IOC_PAD_PAD_CTL_PS_MASK;
    HPM_IOC->PAD[IOC_PAD_PB02].FUNC_CTL = IOC_PB02_FUNC_CTL_I2C0_SCL | IOC_PAD_FUNC_CTL_LOOP_BACK_MASK;
    HPM_IOC->PAD[IOC_PAD_PB03].FUNC_CTL = IOC_PB03_FUNC_CTL_I2C0_SDA | IOC_PAD_FUNC_CTL_LOOP_BACK_MASK;
    i2c_config_t cfg = {.i2c_mode = i2c_mode_fast, .is_10bit_addressing = false};
    ina_configured = i2c_init_master(HPM_I2C0, clock_get_frequency(clock_i2c0), &cfg) == status_success &&
                     ina_setup();
}

void mini_background(void)
{
    if (ms - last_ina < (power_active() ? 2U : 10U)) return;
    last_ina = ms;
    uint16_t bus, shunt;
    bool valid = ina_configured && ina_read(1, &shunt) && ina_read(2, &bus);
    if (valid) {
        shunt_raw = (int16_t)shunt;
        bus_mv = (bus * 5U + 2) / 4;
    }
    ina_ok = valid;
    power_sample(valid, bus_mv, shunt_raw);
}

bool mini_dap_ready(void) { return dap_valid >= 4; }
bool mini_io_ready(void) { return uart_valid >= 4; }

void mini_uart_lights(unsigned port, bool tx, bool rx)
{
    if (port == 1) rs_end = ms + 20;
    else {
        if (tx) tx_end = ms + 20;
        if (rx) rx_end = ms + 20;
    }
}

void mini_service(uint32_t now, const struct bridge *bus)
{
    adc_poll(now);
    if (dm_port_live && !mini_dap_ready()) {
        DAP_TransferAbort = 1;
        dm_release_pins();
        DAP_Data.debug_port = DAP_PORT_DISABLED;
    }
    if (now == ms) return;
    can = bus;
    ms = now;
    switch_bits = (!mini_read(IOC_PAD_PB08) ? 1U : 0U) | (!mini_read(IOC_PAD_PB09) ? 2U : 0U);
    uint32_t traffic = bus->stats.received + bus->stats.completed;
    if (traffic != can_count) can_end = ms + 20;
    can_count = traffic;
    mini_write(IOC_PAD_PA12, (int32_t)(now - tx_end) >= 0);
    mini_write(IOC_PAD_PA13, (int32_t)(now - rx_end) >= 0);
    mini_write(IOC_PAD_PA14, (int32_t)(now - rs_end) >= 0);
    mini_write(IOC_PAD_PY03, (int32_t)(now - can_end) >= 0);
    mini_write(IOC_PAD_PY02, !bus->fault && bus->state != BUS_OFF && bus->state != PASSIVE);
    mini_hid_poll(now);
}

uint32_t mini_uptime(void) { return ms; }

bool mini_isp_idle(void)
{
    return can && !can->running && can->state == STOPPED && mini_dap_idle() && mini_serial_idle();
}

void mini_status(uint8_t *data)
{
    uint32_t flags = adc_ok | (ina_ok << 1) | (mini_dap_ready() << 2) | (mini_io_ready() << 3) |
                     (dm_port_live << 4) | (((HPM_GPIO0->DO[1].VALUE >> 7) & 1U) << 5) |
                     (!mini_read(IOC_PAD_PB11) << 6) | (switch_bits << 8) | power_flags();
    const uint32_t report[16] = {
        0x31304d44, ms, flags, vtref, vref, bus_mv, (uint32_t)((int32_t)shunt_raw * INA_UA_PER_COUNT),
        clock_get_frequency(clock_cpu0), can ? can->clock : 0, can ? can->state : STOPPED,
        can ? can->fault : 0, can ? can->stats.sent : 0, can ? can->stats.received : 0,
        HPM_GPIO0->DO[0].VALUE, HPM_GPIO0->DO[1].VALUE, ((HPM_GPIO0->DO[14].VALUE >> 2) & 63u) | power_details()
    };
    memcpy(data, report, sizeof report);
}
