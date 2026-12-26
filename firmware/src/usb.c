#include "usbd_core.h"
#include "hpm_otp_drv.h"
#include "hpm_usb_device.h"
#include "hpm_usb_drv.h"
#include "bridge.h"

#define EP_IN 0x81
#define EP_OUT 0x02
#define OS_CODE 0x20

#define CAN_INTERFACE(mps)                                                                                   \
    USB_INTERFACE_DESCRIPTOR_INIT(0, 0, 2, 0xff, 0xff, 0, 4),                                                \
        USB_ENDPOINT_DESCRIPTOR_INIT(EP_IN, USB_ENDPOINT_TYPE_BULK, mps, 0),                                 \
        USB_ENDPOINT_DESCRIPTOR_INIT(EP_OUT, USB_ENDPOINT_TYPE_BULK, mps, 0)

#include "descriptors.h"
static const uint8_t bos[] = {
    USB_BOS_HEADER_DESCRIPTOR_INIT(5 + USB_BOS_CAP_PLATFORM_WINUSB_DESCRIPTOR_LEN, 1),
    USB_BOS_CAP_PLATFORM_WINUSB_DESCRIPTOR_INIT(OS_CODE, sizeof os_set)};
static const struct usb_msosv2_descriptor os_desc = {
    .vendor_code = OS_CODE, .compat_id = (const uint8_t *)&os_set, .compat_id_len = sizeof os_set};
static const struct usb_bos_descriptor bos_desc = {.string = bos, .string_len = sizeof bos};
static char serial[33];

static const uint8_t *get_device(uint8_t speed)
{
    (void)speed;
    return device;
}
static const uint8_t *get_qualifier(uint8_t speed)
{
    (void)speed;
    return qualifier;
}
static const uint8_t *get_config(uint8_t speed) { return speed == USB_SPEED_HIGH ? hs : fs; }
static const uint8_t *get_other(uint8_t speed) { return speed == USB_SPEED_HIGH ? other_fs : other_hs; }
static const char *get_string(uint8_t speed, uint8_t index)
{
    (void)speed;
    static const char *const strings[] = {
        "\x09\x04", "Debug Mini", MINI_PRODUCT, serial, "gs_usb", "CMSIS-DAP v2",
        "Debug Mini UART", "Debug Mini RS485", "Debug Mini AUX"
    };
    return index < sizeof strings / sizeof strings[0] ? strings[index] : NULL;
}
static const struct usb_descriptor desc = {.device_descriptor_callback = get_device,
                                           .config_descriptor_callback = get_config,
                                           .device_quality_descriptor_callback = get_qualifier,
                                           .other_speed_descriptor_callback = get_other,
                                           .string_descriptor_callback = get_string,
                                           .msosv2_descriptor = &os_desc,
                                           .bos_descriptor = &bos_desc};

USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX static uint8_t out_buf[512];
USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX static uint8_t in_buf[128];
static struct bridge *bus;
static bool configured, armed, pending, flush_failed;
static uint32_t pending_len, sending;

static void forget_transfers(void)
{
    armed = pending = false;
    pending_len = sending = 0;
}

/* Flush the CAN pair and preserve its USB data toggles. */
static bool flush_pair(void)
{
    const uint32_t mask = (1u << 17) | (1u << 2);
    if (armed || sending || flush_failed) {
        HPM_USB0->ENDPTFLUSH = mask;
        for (unsigned retry = 0; retry < 100000; ++retry) {
            if (HPM_USB0->ENDPTFLUSH & mask) continue;
            if (!((HPM_USB0->ENDPTPRIME | HPM_USB0->ENDPTSTAT) & mask)) {
                HPM_USB0->ENDPTCOMPLETE = mask;
                /* Retire the previous transfer length before re-priming. */
                dcd_qhd_t *list = (dcd_qhd_t *)(uintptr_t)HPM_USB0->ENDPTLISTADDR;
                const unsigned idx[] = {2 * (EP_IN & 15) + 1, 2 * EP_OUT};
                for (unsigned i = 0; i < 2; ++i) {
                    dcd_qhd_t *q = &list[idx[i]];
                    q->qtd_overlay.token = 0;
                    q->qtd_overlay.next = USB_SOC_DCD_QTD_NEXT_INVALID;
                }
                __asm volatile("fence iorw, iorw" ::: "memory");
                flush_failed = false;
                forget_transfers();
                return true;
            }
            HPM_USB0->ENDPTFLUSH = mask;
        }
        ++bus->stats.usb_errors;
        flush_failed = true;
        return false;
    }
    forget_transfers();
    return true;
}

static int request(uint8_t id, struct usb_setup_packet *s, uint8_t **p, uint32_t *n)
{
    (void)id;
    if (!configured || (flush_failed && s->bRequest != 2)) return -1;
    /* Route gs_usb requests to interface 0. */
    if (s->wIndex != 0) return -1;
    if (s->bmRequestType == 0xc1 && s->bRequest == 0x35 && s->wValue < 3 && (s->wLength == 40 || s->wLength == 44)) {
        mini_reader_diag(*p, s->wValue, s->wLength);
        *n = s->wLength;
        return 0;
    }
    if (s->bmRequestType == 0xc1 && s->bRequest == 0x33 && s->wValue < 3 && s->wLength == 32) {
        mini_uart_diag(*p, s->wValue);
        *n = 32;
        return 0;
    }
    if (s->bmRequestType == 0xc1 && s->bRequest == 0x32 && !s->wValue && s->wLength == 32) {
        power_diag(*p);
        *n = 32;
        return 0;
    }
    if (s->bmRequestType == 0xc1 && s->bRequest == 0x31 && s->wValue < 3 && s->wLength == 32) {
        mini_port_stats(*p, s->wValue);
        *n = 32;
        return 0;
    }
    uint32_t generation = bus->generation;
    int len = bridge_control(bus, s->bmRequestType, s->bRequest, s->wValue, s->wIndex, *p, s->wLength);
    if (len < 0) return -1;
    if (generation != bus->generation && !flush_pair()) return -1;
    *n = (uint32_t)len;
    return 0;
}

static void event(uint8_t id, uint8_t e)
{
    (void)id;
    dm_event(e);
    mini_usb_event(e);
    switch (e) {
    case USBD_EVENT_RESET:
    case USBD_EVENT_DISCONNECTED:
        configured = flush_failed = false;
        forget_transfers();
        bridge_reset(bus);
        bus->nom = bus->data = (struct timing){0};
        break;
    case USBD_EVENT_CONFIGURED:
        bridge_reset(bus);
        configured = true;
        (void)flush_pair();
        break;
    case USBD_EVENT_SUSPEND:
        bridge_reset(bus);
        (void)flush_pair();
        break;
    default:
        break;
    }
}

static void out_done(uint8_t id, uint8_t ep, uint32_t n)
{
    (void)id;
    (void)ep;
    if (!armed) return;
    armed = false;
    pending = true;
    pending_len = n;
}

static void in_done(uint8_t id, uint8_t ep, uint32_t n)
{
    (void)id;
    (void)ep;
    if (sending && n != sending) {
        ++bus->stats.usb_errors;
        bridge_fail(bus, USB_FAILED);
    }
    sending = 0;
}

void usb_poll(uint32_t now)
{
    if (!configured || flush_failed) return;
    if (pending) {
        pending = false;
        bridge_out(bus, out_buf, pending_len, now);
    }
    if (!armed && bridge_ready(bus)) {
        if (usbd_ep_start_read(0, EP_OUT, out_buf, sizeof out_buf)) {
            ++bus->stats.usb_errors;
            bridge_fail(bus, USB_FAILED);
        } else
            armed = true;
    }
    if (!sending) {
        sending = bridge_in(bus, in_buf);
        if (sending && usbd_ep_start_write(0, EP_IN, in_buf, sending)) {
            ++bus->stats.usb_errors;
            sending = 0;
            bridge_fail(bus, USB_FAILED);
        }
    }
}

/* Set the high-speed CDC notification interval to 1 ms. */
static void cdc_poll_interval(uint8_t *desc, size_t len)
{
    for (size_t i = 0; i + 2 <= len && desc[i] >= 2; i += desc[i]) {
        if (desc[i] != 7 || i + 7 > len || desc[i + 1] != 5) continue;
        uint8_t ep = desc[i + 2];
        if (desc[i + 3] == 3 && (ep == 0x85 || ep == 0x87 || ep == 0x89))
            desc[i + 6] = 4;
    }
}

void usb_init_bridge(struct bridge *b)
{
    static struct usbd_interface iface = {.vendor_handler = request};
    static struct usbd_endpoint in = {.ep_addr = EP_IN, .ep_cb = in_done};
    static struct usbd_endpoint out = {.ep_addr = EP_OUT, .ep_cb = out_done};
    bus = b;
    for (unsigned i = 0; i < 4; ++i) {
        uint32_t word = otp_read_from_shadow(OTP_SOC_UUID_IDX + i);
        for (unsigned j = 0; j < 8; ++j)
            serial[8 * i + j] = "0123456789abcdef"[(word >> (28 - 4 * j)) & 15];
    }
    cdc_poll_interval(hs, sizeof hs);
    cdc_poll_interval(other_hs, sizeof other_hs);
    usbd_desc_register(0, &desc);
    usbd_add_interface(0, &iface);
    usbd_add_endpoint(0, &in);
    usbd_add_endpoint(0, &out);
    dm_register(serial);
    mini_hid_register();
    usbd_initialize(0, CONFIG_HPM_USBD_BASE, event);
    /* Sense external VBUS through R23. */
    HPM_USB0->OTGSC &= ~USB_OTGSC_VD_MASK;
    usb_phy_using_external_vbus(HPM_USB0);
}
