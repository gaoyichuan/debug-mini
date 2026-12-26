#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "hpm_common.h"
#include "hpm_soc.h"
#include "hpm_clock_drv.h"
#include "hpm_gpio_drv.h"
#include "hpm_pmic_iomux.h"

#define BOARD_NAME "debug_mini"
#define BOARD_RUNNING_CORE HPM_CORE0
#define BOARD_APP_CAN_BASE HPM_MCAN0
#define BOARD_FLASH_BASE_ADDRESS 0x80000000UL
#define BOARD_FLASH_SIZE (1024UL * 1024)

void board_init(void);
void board_enter_isp(void);
void board_init_usb(USB_Type *ptr);
void board_delay_ms(uint32_t ms);
void board_delay_us(uint32_t us);
uint32_t board_init_can_clock(MCAN_Type *ptr);
void board_can_drive(bool active);
void mini_pin_out(unsigned pad, bool high);
void mini_pin_in(unsigned pad);
void mini_write(unsigned pad, bool high);
bool mini_read(unsigned pad);

static inline void mini_vout_disable(void)
{
    HPM_GPIO0->DO[1].CLEAR = 1u << 7;
    __asm volatile("fence io,io" ::: "memory");
    /* Hold the feedback input low while EN is low. */
    mini_pin_out(IOC_PAD_PB10, false);
}
