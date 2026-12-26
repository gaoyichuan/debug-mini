#pragma once
#include <stdint.h>
#include <stdbool.h>
#define DAP_OUT 0x03
#define DAP_IN 0x83
#define CDC_OUT 0x04
#define CDC_IN 0x84
#define CDC_INT 0x85
void dm_register(const char *serial);
void dm_event(uint8_t event);
void dm_service(void);
void dm_debug_poll(void);
void dm_uart_poll(void);
void dm_uart_event(uint8_t event);
void dm_uart_register(void);
