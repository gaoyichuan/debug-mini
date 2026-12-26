#pragma once
#include "board.h"
#define MINI_PRODUCT "Debug Mini"
#define MINI_FW_VERSION "0.3.15-isp"
#define MINI_USB_VERSION 0x0315

struct bridge;
extern const char *dm_serial;
bool mini_dap_idle(void);
bool mini_serial_idle(void);
bool mini_isp_idle(void);
bool mini_isp_request(const uint8_t *p);
void mini_isp_cancel(void);
void mini_isp_poll(uint32_t now);
uint32_t mini_uptime(void);
void mini_reader_diag(uint8_t *data, unsigned port, unsigned length);
void mini_uart_diag(uint8_t *data, unsigned port);
void mini_init(void);
void mini_service(uint32_t now, const struct bridge *bus);
void mini_background(void);
bool mini_dap_ready(void);
bool mini_io_ready(void);
void mini_usb_event(uint8_t event);
void mini_hid_register(void);
void mini_port_stats(uint8_t *p, unsigned port);

#define MINI_HID_EP 0x8a
#define MINI_HID_DESC_BYTES 25
void mini_hid_poll(uint32_t now);
void mini_status(uint8_t *data);
void mini_uart_lights(unsigned port, bool tx, bool rx);
void power_init(void);
void power_off(void);
bool power_on(uint32_t mv, uint32_t expected_mode);
bool power_active(void);
uint32_t power_flags(void);
uint32_t power_details(void);
void power_sample(bool valid, uint16_t mv, int16_t shunt);
void power_diag(uint8_t *data);
