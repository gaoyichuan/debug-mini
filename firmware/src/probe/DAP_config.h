#pragma once
#include <string.h>
#include "mini.h"
#include "hpm_csr_drv.h"
#include "cmsis_compiler.h"
#include "probe.h"

#define CPU_CLOCK 480000000U
#define IO_PORT_WRITE_CYCLES 10U
#define DELAY_SLOW_CYCLES 1U
#define DAP_SWD 1
#define DAP_JTAG 1
#define DAP_JTAG_DEV_CNT 8U
#define DAP_DEFAULT_PORT 1U
#define DAP_DEFAULT_SWJ_CLOCK 1000000U
#define DAP_PACKET_SIZE 512U
#define DAP_PACKET_COUNT 8U
#define SWO_UART 0
#define SWO_MANCHESTER 0
#define SWO_STREAM 0
#define TIMESTAMP_CLOCK 24000000U
#define DAP_UART 0
#define DAP_UART_USB_COM_PORT 1
#define TARGET_FIXED 0
extern volatile bool dm_port_live, dm_online;
extern uint32_t dm_last_service;

static inline uint8_t dm_copy(char *out, const char *s)
{
    const size_t n = strlen(s) + 1;
    memcpy(out, s, n);
    return (uint8_t)n;
}
static inline uint8_t DAP_GetVendorString(char *s) { return dm_copy(s, "Debug Mini"); }
static inline uint8_t DAP_GetSerNumString(char *s) { return dm_copy(s, dm_serial); }
static inline uint8_t DAP_GetProductString(char *s) { return dm_copy(s, MINI_PRODUCT); }
static inline uint8_t DAP_GetProductFirmwareVersionString(char *s) { return dm_copy(s, "2651-" MINI_FW_VERSION); }
static inline uint8_t DAP_GetTargetDeviceVendorString(char *s)
{
    (void)s;
    return 0;
}
static inline uint8_t DAP_GetTargetDeviceNameString(char *s)
{
    (void)s;
    return 0;
}
static inline uint8_t DAP_GetTargetBoardVendorString(char *s)
{
    (void)s;
    return 0;
}
static inline uint8_t DAP_GetTargetBoardNameString(char *s)
{
    (void)s;
    return 0;
}

#define DCLK (1U << 27)
#define DIO (1U << 29)
#define DTDI (1U << 30)
#define DTDO (1U << 28)
#define DRST (1U << 31)
#define DTRST (1U << 16)
#define DDIR (1U << 17)
#define DPINS (DCLK | DIO | DTDI | DTDO | DDIR)
#define FOUT (HPM_FGPIO->DO[GPIO_DO_GPIOA])
#define FDIR (HPM_FGPIO->OE[GPIO_OE_GPIOA])
#define FREAD (HPM_FGPIO->DI[GPIO_DI_GPIOA].VALUE)

void dm_configure_pins(void);
void dm_release_pins(void);
void dm_setup_pins(void);
#define PORT_OFF dm_release_pins
#define DAP_SETUP dm_configure_pins
static inline void PORT_JTAG_SETUP(void) { dm_setup_pins(); }
static inline void PORT_SWD_SETUP(void) { dm_setup_pins(); }
static inline void LED_CONNECTED_OUT(uint32_t b) { (void)b; }
static inline void LED_RUNNING_OUT(uint32_t b) { (void)b; }

void dm_jtag_clock(uint32_t hz);
void dm_jtag_reset_observer(void);
/* Long DAP blocks must leave time for MCAN and the serial bridge. */
__STATIC_FORCEINLINE uint32_t dm_cycles(void) { return read_csr(CSR_MCYCLE); }
__STATIC_FORCEINLINE void dm_yield(uint32_t now)
{
    if ((uint32_t)(now - dm_last_service) >= CPU_CLOCK / 40000U) {
        dm_last_service = now;
        dm_service();
    }
}
__STATIC_FORCEINLINE void dm_pin_delay(uint32_t delay)
{
    uint32_t t = dm_cycles();
    if (delay >= CPU_CLOCK / 40000U) {
        while ((uint32_t)(dm_cycles() - t) < delay && dm_online)
            dm_yield(dm_cycles());
    } else {
        while ((uint32_t)(dm_cycles() - t) < delay)
            __asm volatile("nop");
    }
}
static inline uint32_t TIMESTAMP_GET(void)
{
    dm_yield(dm_cycles());
    return HPM_MCHTMR->MTIME & 0xffffffffu;
}
__STATIC_FORCEINLINE void PIN_SWCLK_TCK_SET(void)
{
    __asm volatile("fence io,io" ::: "memory");
    FOUT.SET = DCLK;
    dm_yield(dm_cycles());
}
__STATIC_FORCEINLINE void PIN_SWCLK_TCK_CLR(void)
{
    FOUT.CLEAR = DCLK;
    __asm volatile("fence io,io" ::: "memory");
}
__STATIC_FORCEINLINE uint32_t PIN_SWCLK_TCK_IN(void) { return !!(FREAD & DCLK); }
__STATIC_FORCEINLINE void PIN_SWDIO_TMS_SET(void) { FOUT.SET = DIO; }
__STATIC_FORCEINLINE void PIN_SWDIO_TMS_CLR(void) { FOUT.CLEAR = DIO; }
__STATIC_FORCEINLINE uint32_t PIN_SWDIO_TMS_IN(void) { return !!(FREAD & DIO); }
__STATIC_FORCEINLINE uint32_t PIN_SWDIO_IN(void) { return PIN_SWDIO_TMS_IN(); }
__STATIC_FORCEINLINE void PIN_SWDIO_OUT(uint32_t b)
{
    if (b & 1)
        FOUT.SET = DIO;
    else
        FOUT.CLEAR = DIO;
    /* Separate SWDIO changes from falling SWCLK. */
    __asm volatile("fence io,io\n nop\n nop" ::: "memory");
}
__STATIC_FORCEINLINE void PIN_SWDIO_OUT_ENABLE(void)
{
    if (dm_port_live) {
        FOUT.SET = DDIR;
        __asm volatile("fence io,io" ::: "memory");
        FDIR.SET = DIO;
    }
    __asm volatile("fence io,io" ::: "memory");
}
__STATIC_FORCEINLINE void PIN_SWDIO_OUT_DISABLE(void)
{
    FDIR.CLEAR = DIO;
    __asm volatile("fence io,io" ::: "memory");
    FOUT.CLEAR = DDIR;
    __asm volatile("fence io,io" ::: "memory");
}
__STATIC_FORCEINLINE uint32_t PIN_TDI_IN(void) { return !!(FREAD & DTDI); }
__STATIC_FORCEINLINE uint32_t PIN_TDO_IN(void) { return !!(FREAD & DTDO); }
__STATIC_FORCEINLINE void PIN_TDI_OUT(uint32_t b)
{
    if (b & 1)
        FOUT.SET = DTDI;
    else
        FOUT.CLEAR = DTDI;
}
/* Read reset state from the inverted FET drive. */
__STATIC_FORCEINLINE uint32_t PIN_nTRST_IN(void) { return !(HPM_GPIO0->DO[0].VALUE & DTRST); }
__STATIC_FORCEINLINE uint32_t PIN_nRESET_IN(void) { return !(HPM_GPIO0->DO[0].VALUE & DRST); }
__STATIC_FORCEINLINE void dm_open_drain(uint32_t mask, uint32_t b)
{
    uint32_t irq = disable_global_irq(CSR_MSTATUS_MIE_MASK);
    if ((b & 1U) || !dm_port_live)
        HPM_GPIO0->DO[0].CLEAR = mask;
    else
        HPM_GPIO0->DO[0].SET = mask;
    restore_global_irq(irq);
}
__STATIC_FORCEINLINE void PIN_nTRST_OUT(uint32_t b) { dm_open_drain(DTRST, b); }
__STATIC_FORCEINLINE void PIN_nRESET_OUT(uint32_t b) { dm_open_drain(DRST, b); }
static inline uint8_t RESET_TARGET(void)
{
    PIN_nRESET_OUT(0);
    dm_pin_delay(CPU_CLOCK / 100U);
    PIN_nRESET_OUT(1);
    return 0;
}
