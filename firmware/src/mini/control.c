#include <string.h>
#include "usbd_core.h"
#include "mini.h"

static const uint8_t reports[] = {
    0x06, 0x31, 0xff, 0x09, 0x01, 0xa1, 0x01, /* vendor collection */
    0x15, 0, 0x26, 0xff, 0x00, 0x75, 8, 0x95, 64,
    0x09, 0x02, 0x81, 0x02, 0x09, 0x03, 0xb1, 0x02, 0xc0
};
_Static_assert(sizeof reports == MINI_HID_DESC_BYTES, "HID descriptor length");
USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX static uint8_t tx[64];
static bool configured, suspended, busy;
static uint32_t last;
static bool info_pending;
static uint32_t info_since;

/* INFO selects exactly one Feature GET. Input reports always carry DM01. */
static void info_report(uint8_t *p)
{
    _Static_assert(sizeof MINI_PRODUCT <= 12 && sizeof MINI_FW_VERSION <= 16, "INFO fields");
    memset(p, 0, 64);
    memcpy(p, "INFO", 4);
    memcpy(p + 4, MINI_PRODUCT, sizeof MINI_PRODUCT);
    memcpy(p + 16, MINI_FW_VERSION, sizeof MINI_FW_VERSION);
    memcpy(p + 32, dm_serial, 32);
}

static int hid_control(uint8_t id, struct usb_setup_packet *s, uint8_t **data, uint32_t *len)
{
    (void)id;
    if (s->wIndex != 8 || !configured || suspended) return -1;
    if (s->bmRequestType == 0xa1 && s->bRequest == 1 &&
        (s->wValue == 0x300 || s->wValue == 0x100) && s->wLength == 64) {
        if (s->wValue == 0x300 && info_pending) {
            info_pending = false;
            if (mini_uptime() - info_since < 1000) info_report(*data);
            else mini_status(*data);
        } else mini_status(*data);
        *len = 64;
        return 0;
    }
    if (s->bmRequestType == 0x21 && s->bRequest == 9 &&
        s->wValue == 0x300 && s->wLength == 64 && *len == 64) {
        info_pending = false;
        if (!memcmp(*data, "INFO", 4)) {
            info_since = mini_uptime();
            info_pending = true;
            return 0;
        }
        if (!memcmp(*data, "DMUP", 4)) return mini_isp_request(*data) ? 0 : -1;
        uint32_t args[2];
        memcpy(args, *data + 4, sizeof args);
        if (!memcmp(*data, "VON1", 4)) {
            static const uint8_t reserved[52] = {0};
            if (memcmp(*data + 12, reserved, sizeof reserved)) return -1;
            return power_on(args[0], args[1]) ? 0 : -1;
        }
        if (memcmp(*data, "VOUT", 4) || args[0]) return -1;
        power_off();
        return 0;
    }
    if (s->bmRequestType == 0x21 && s->bRequest == 10 && !s->wLength) return 0;
    return -1;
}

static void done(uint8_t id, uint8_t ep, uint32_t n)
{
    (void)id;
    (void)ep;
    (void)n;
    busy = false;
}

void mini_usb_event(uint8_t event)
{
    switch (event) {
    case USBD_EVENT_RESET:
    case USBD_EVENT_DISCONNECTED:
    case USBD_EVENT_CONFIGURED:
        configured = event == USBD_EVENT_CONFIGURED;
        suspended = busy = false;
        break;
    case USBD_EVENT_SUSPEND:
        suspended = true;
        break;
    case USBD_EVENT_RESUME:
        suspended = false;
        return;
    default:
        return;
    }
    info_pending = false;
    mini_isp_cancel();
}

void mini_hid_register(void)
{
    static struct usbd_interface hid = {
        .class_interface_handler = hid_control,
        .hid_report_descriptor = reports,
        .hid_report_descriptor_len = sizeof reports,
    };
    static struct usbd_endpoint ep = {.ep_addr = MINI_HID_EP, .ep_cb = done};
    usbd_add_interface(0, &hid);
    usbd_add_endpoint(0, &ep);
}

void mini_hid_poll(uint32_t now)
{
    mini_isp_poll(now);
    if (!configured || suspended || busy || now - last < 100) return;
    last = now;
    mini_status(tx);
    busy = usbd_ep_start_write(0, MINI_HID_EP, tx, sizeof tx) == 0;
}
