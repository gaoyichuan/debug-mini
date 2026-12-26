#pragma once
#include "probe.h"
#include "usb_cdc.h"
#include "mini.h"

#define COMBO_IFACES 9
#define COMBO_BYTES (32 + 2 * 23 + 3 * CDC_ACM_DESCRIPTOR_LEN + 25)
#define COMBO_POWER 500
#define DAP_INTERFACE(alt, mps) \
    USB_INTERFACE_DESCRIPTOR_INIT(1, alt, 2, 0xff, 0, 0, 5), \
    USB_ENDPOINT_DESCRIPTOR_INIT(DAP_OUT, USB_ENDPOINT_TYPE_BULK, mps, 0), \
    USB_ENDPOINT_DESCRIPTOR_INIT(DAP_IN, USB_ENDPOINT_TYPE_BULK, mps, 0)
#define COMBO_FUNCTIONS(mps) \
    CAN_INTERFACE(mps), DAP_INTERFACE(0, mps), DAP_INTERFACE(1, mps), \
    CDC_ACM_DESCRIPTOR_INIT(2, CDC_INT, CDC_OUT, CDC_IN, mps, 6), \
    CDC_ACM_DESCRIPTOR_INIT(4, 0x87, 0x06, 0x86, mps, 7), \
    CDC_ACM_DESCRIPTOR_INIT(6, 0x89, 0x08, 0x88, mps, 8), \
    USB_INTERFACE_DESCRIPTOR_INIT(8, 0, 1, 3, 0, 0, USB_STRING_PRODUCT_INDEX), \
    9, 0x21, 0x11, 0x01, 0, 1, 0x22, WBVAL(MINI_HID_DESC_BYTES), \
    USB_ENDPOINT_DESCRIPTOR_INIT(MINI_HID_EP, USB_ENDPOINT_TYPE_INTERRUPT, 64, 8)

/* Shared test PID. Assign a dedicated VID/PID before distributing devices. */
static const uint8_t device[] = {USB_DEVICE_DESCRIPTOR_INIT(USB_2_1, 0xef, 2, 1, 0x1209, 0x0001, MINI_USB_VERSION, 1)};
static const uint8_t qualifier[] = {USB_DEVICE_QUALIFIER_DESCRIPTOR_INIT(USB_2_1, 0xef, 2, 1, 1)};
static uint8_t hs[] = {USB_CONFIG_DESCRIPTOR_INIT(COMBO_BYTES, COMBO_IFACES, 1, USB_CONFIG_BUS_POWERED, COMBO_POWER),
                             COMBO_FUNCTIONS(512)};
static const uint8_t fs[] = {USB_CONFIG_DESCRIPTOR_INIT(COMBO_BYTES, COMBO_IFACES, 1, USB_CONFIG_BUS_POWERED, COMBO_POWER),
                             COMBO_FUNCTIONS(64)};
static uint8_t other_hs[] = {
    USB_OTHER_SPEED_CONFIG_DESCRIPTOR_INIT(COMBO_BYTES, COMBO_IFACES, 1, USB_CONFIG_BUS_POWERED, COMBO_POWER),
    COMBO_FUNCTIONS(512)};
static const uint8_t other_fs[] = {
    USB_OTHER_SPEED_CONFIG_DESCRIPTOR_INIT(COMBO_BYTES, COMBO_IFACES, 1, USB_CONFIG_BUS_POWERED, COMBO_POWER),
    COMBO_FUNCTIONS(64)};
_Static_assert(sizeof hs == COMBO_BYTES && sizeof fs == COMBO_BYTES, "composite length");

/* Separate WinUSB functions for CAN and DAP. */
struct __attribute__((packed)) win_function {
    uint16_t length, type;
    uint8_t interface, reserved;
    uint16_t total, compat_len, compat_type;
    char compatible[8], sub[8];
    uint16_t prop_len, prop_type, data_type, name_len;
    uint16_t name[21], value_len, value[40];
};
struct __attribute__((packed)) os_descriptors {
    uint8_t header[10];
    struct win_function f[2];
};
_Static_assert(sizeof(struct win_function) == 160, "WCID function length");
#define WIN_FUNCTION(i, guid)                                                                                \
    {8, 2, i, 0, 160, 20, 3, "WINUSB", "", 132, 4, 7, 42, u"DeviceInterfaceGUIDs", 80, guid}
static const struct os_descriptors composite_os = {
    {USB_MSOSV2_COMP_ID_SET_HEADER_DESCRIPTOR_INIT(sizeof(struct os_descriptors))},
    {WIN_FUNCTION(0, u"{2395B471-C3E9-4C90-87CF-BF79A272E8A9}"),
     WIN_FUNCTION(1, u"{CDB3B5AD-293B-4663-AA36-1AAE46463776}")}};
#define os_set composite_os
