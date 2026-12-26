/* SPDX-License-Identifier: BSD-3-Clause
 * Clock/boot setup adapted from HPMicro hpm5300evk (HPM SDK v1.13.0).
 * Copyright (c) 2023-2026 HPMicro
 */
#include "board.h"
#include "hpm_usb_drv.h"
#include "hpm_pllctlv2_drv.h"
#include "hpm_pcfg_drv.h"
#include "hpm_romapi.h"
#include "hpm_ppor_drv.h"

__attribute__((section(".nor_cfg_option"), used))
const uint32_t option[4] = {0xfcf90002, 5, 0x1000, 0};

/* IOC indices are contiguous in banks of 32, including the Y bank. */
void mini_write(unsigned pad, bool high)
{
    gpio_write_pin(HPM_GPIO0, pad / 32, pad % 32, high);
}

bool mini_read(unsigned pad)
{
    return gpio_read_pin(HPM_GPIO0, pad / 32, pad % 32) != 0;
}

static void mux_gpio(unsigned pad)
{
    HPM_IOC->PAD[pad].FUNC_CTL = IOC_PAD_FUNC_CTL_ALT_SELECT_SET(0);
    if (pad >= IOC_PAD_PY00)
        HPM_PIOC->PAD[pad].FUNC_CTL = PIOC_PY02_FUNC_CTL_SOC_GPIO_Y_02;
}

void mini_pin_out(unsigned pad, bool high)
{
    gpio_set_pin_output_with_initial(HPM_GPIO0, pad / 32, pad % 32, high);
    mux_gpio(pad);
}

void mini_pin_in(unsigned pad)
{
    gpio_set_pin_input(HPM_GPIO0, pad / 32, pad % 32);
    mux_gpio(pad);
}

static void safe_pins(void)
{
    mini_pin_out(IOC_PAD_PB07, false); /* VOUT_EN */
    mini_pin_out(IOC_PAD_PA24, true);  /* AXC4T774 OE_N */
    mini_pin_out(IOC_PAD_PA31, false); /* 2N7002 gates, low releases reset */
    mini_pin_out(IOC_PAD_PA16, false);
    mini_pin_out(IOC_PAD_PA17, false);
    mini_pin_out(IOC_PAD_PA00, true);  /* TCAN1044V STB is tied low */
    mini_pin_in(IOC_PAD_PA01);
    mini_pin_out(IOC_PAD_PB13, false); /* RS485 DE */
    mini_pin_out(IOC_PAD_PB15, true);
    mini_pin_in(IOC_PAD_PB14);
    for (unsigned i = 8; i <= 10; ++i) mini_pin_in(IOC_PAD_PA00 + i);
    mini_pin_in(IOC_PAD_PA15);
    for (unsigned i = 20; i <= 23; ++i) mini_pin_in(IOC_PAD_PA00 + i);
    mini_pin_out(IOC_PAD_PA19, false);
    for (unsigned i = 4; i <= 7; ++i) mini_pin_out(IOC_PAD_PY00 + i, false);
    for (unsigned i = 8; i <= 11; ++i) mini_pin_in(IOC_PAD_PB00 + i);
    for (unsigned i = 11; i <= 14; ++i) mini_pin_out(IOC_PAD_PA00 + i, true);
    mini_pin_out(IOC_PAD_PA18, true);
    mini_pin_out(IOC_PAD_PY02, true);
    mini_pin_out(IOC_PAD_PY03, true);
}

void board_init(void)
{
    clock_add_to_group(clock_gpio, 0);
    clock_connect_group_to_cpu(0, 0);
    safe_pins();
    /* Allow pending SYSCTL requests to finish. */
    for (unsigned i = 0; i < 100000 && sysctl_resource_any_is_busy(HPM_SYSCTL); ++i) {}
    if (clock_get_frequency(clock_cpu0) == PLLCTL_SOC_PLL_REFCLK_FREQ) {
        pllctlv2_xtal_set_rampup_time(HPM_PLLCTLV2, 32U * 1000U * 9U);
        sysctl_clock_set_preset(HPM_SYSCTL, 2);
    }
    clock_add_to_group(clock_cpu0, 0);
    clock_add_to_group(clock_ahb, 0);
    clock_add_to_group(clock_lmm0, 0);
    clock_add_to_group(clock_mchtmr0, 0);
    clock_add_to_group(clock_rom, 0);
    clock_add_to_group(clock_gpio, 0);
    clock_add_to_group(clock_hdma, 0);
    clock_add_to_group(clock_xpi0, 0);
    clock_connect_group_to_cpu(0, 0);
    pcfg_dcdc_set_voltage(HPM_PCFG, 1275);
    sysctl_config_cpu0_domain_clock(HPM_SYSCTL, clock_source_pll0_clk0, 2, 3);
    pllctlv2_init_pll_with_freq(HPM_PLLCTLV2, PLLCTLV2_PLL_PLL0, 960000000);
    pllctlv2_set_postdiv(HPM_PLLCTLV2, 0, 0, pllctlv2_div_1p0);
    pllctlv2_set_postdiv(HPM_PLLCTLV2, 0, 1, pllctlv2_div_1p6);
    pllctlv2_set_postdiv(HPM_PLLCTLV2, 0, 2, pllctlv2_div_2p4);
    clock_set_source_divider(clock_mchtmr0, clk_src_osc24m, 1);
    clock_update_core_clock();
}

void board_init_usb(USB_Type *ptr)
{
    /* LQFP100 uses dedicated DP, DM and VBUS pins. */
    clock_add_to_group(clock_usb0, 0);
    usb_phy_disable_dp_dm_pulldown(ptr);
    board_delay_ms(5);
}
void board_delay_ms(uint32_t ms) { clock_cpu_delay_ms(ms); }
void board_delay_us(uint32_t us) { clock_cpu_delay_us(us); }

uint32_t board_init_can_clock(MCAN_Type *ptr)
{
    if (ptr != HPM_MCAN0) return 0;
    clock_set_source_divider(clock_can0, clk_src_pll0_clk2, 5);
    clock_add_to_group(clock_can0, 0);
    return clock_get_frequency(clock_can0);
}

void board_can_drive(bool active)
{
    if (active) {
        HPM_IOC->PAD[IOC_PAD_PA01].FUNC_CTL = IOC_PA01_FUNC_CTL_MCAN0_RXD;
        HPM_IOC->PAD[IOC_PAD_PA00].FUNC_CTL = IOC_PA00_FUNC_CTL_MCAN0_TXD;
    } else {
        mini_pin_out(IOC_PAD_PA00, true);
        mini_pin_in(IOC_PAD_PA01);
    }
}

void board_enter_isp(void)
{
    api_boot_arg_t arg = {.U = 0};
    arg.tag = API_BOOT_TAG;
    arg.src = API_BOOT_SRC_ISP;
    arg.peripheral = API_BOOT_PERIPH_USBHID;
    __asm volatile("fence iorw,iorw" ::: "memory");
    (void)rom_enter_bootloader(&arg);
    ppor_reset_mask_set_source_enable(HPM_PPOR, ppor_reset_software);
    ppor_sw_reset(HPM_PPOR, 24);
    for (;;) {}
}
