#include <string.h>
#include "mini.h"
#include "probe.h"
#include "usbd_core.h"

static volatile bool pending;
static uint32_t requested_at;

bool mini_isp_request(const uint8_t *p)
{
    static const uint8_t reserved[20] = {0};
    uint32_t issued;
    memcpy(&issued, p + 40, sizeof issued);
    uint32_t now = mini_uptime();
    if (pending || memcmp(p, "DMUPISP1", 8) || memcmp(p + 8, dm_serial, 32) ||
        memcmp(p + 44, reserved, sizeof reserved) || now < 500 || now - issued > 500 ||
        !mini_isp_idle()) return false;
    requested_at = now;
    pending = true;
    return true;
}

void mini_isp_cancel(void) { pending = false; }

/* Enter ROM from the foreground after EP0 completes SET_REPORT. */
void mini_isp_poll(uint32_t now)
{
    if (!pending) return;
    uint32_t age = now - requested_at;
    if (age > 250 || !mini_isp_idle()) {
        pending = false;
        return;
    }
    if (age < 25 || usbd_get_ep0_next_state(0) != USBD_EP0_STATE_SETUP) return;
    pending = false;
    power_off();
    dm_event(USBD_EVENT_DISCONNECTED);  /* release debug pins and stop UART DMA */
    board_can_drive(false);
    usbd_deinitialize(0);
    board_delay_ms(150);
    board_enter_isp();
}
