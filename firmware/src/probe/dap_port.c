#include "DAP_config.h"
#include "DAP.h"
#include "dap_bounds.h"
#include "hpm_gpiom_drv.h"
#include "usbd_core.h"
#include "hpm_usb_device.h"
#include "dap_session.h"

const char *dm_serial;
volatile bool dm_port_live;
uint32_t dm_last_service;

void dm_release_pins(void)
{
    mini_write(IOC_PAD_PA24, true);
    mini_write(IOC_PAD_PA31, false);
    mini_write(IOC_PAD_PA16, false);
    mini_write(IOC_PAD_PA11, true);
    dm_port_live = false;
    FDIR.CLEAR = DPINS;
}

void dm_configure_pins(void)
{
    dm_release_pins();
    const unsigned bank = GPIO_DO_GPIOA, first = IOC_PAD_PA00, end = 32;
    for (unsigned bit = 0; bit < end; bit++) {
        if (!(DPINS & (1u << bit))) continue;
        unsigned pad = first + bit;
        HPM_IOC->PAD[pad].FUNC_CTL = IOC_PAD_FUNC_CTL_ALT_SELECT_SET(0);
        HPM_IOC->PAD[pad].PAD_CTL = IOC_PAD_PAD_CTL_PE_SET(1) | IOC_PAD_PAD_CTL_PS_SET(1) |
                                    IOC_PAD_PAD_CTL_PRS_SET(2) | IOC_PAD_PAD_CTL_HYS_SET(1) |
                                    IOC_PAD_PAD_CTL_DS_SET(3) | IOC_PAD_PAD_CTL_SPD_SET(0);
        gpiom_set_pin_controller(HPM_GPIOM, bank, bit, gpiom_core0_fast);
        gpiom_enable_pin_visibility(HPM_GPIOM, bank, bit, gpiom_core0_fast);
    }
}

void dm_setup_pins(void)
{
    dm_release_pins();
    dm_jtag_reset_observer();
    uint32_t irq = disable_global_irq(CSR_MSTATUS_MIE_MASK);
    if (!dm_online || !mini_dap_ready()) {
        restore_global_irq(irq);
        return;
    }
    FOUT.SET = DCLK | DIO | DTDI | DDIR;
    FDIR.SET = DCLK | DIO | DTDI | DDIR;
    __asm volatile("fence io,io" ::: "memory");
    dm_port_live = true;
    mini_write(IOC_PAD_PA24, false);
    mini_write(IOC_PAD_PA11, false);
    restore_global_irq(irq);
}

/* ISR owns request head and response tail. The foreground consumes one
 * command at a time with IRQs enabled, and a private copy across USB resets. */
#define DEPTH DAP_PACKET_COUNT
_Static_assert(DAP_PACKET_SIZE == 512 && DAP_JTAG_DEV_CNT == 8, "update dap_bounds.c");
USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX static uint8_t requests[DEPTH][512];
USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX static uint8_t replies[DEPTH][512];
static uint8_t command[512], result[512];
static uint16_t request_len[DEPTH], reply_len[DEPTH];
static volatile unsigned received, consumed, produced, sent, generation;
static volatile bool running, reading, writing, reset_pending;
volatile bool dm_online;
static volatile uint32_t transfer_errors;
static volatile unsigned queued;
static volatile uint8_t setting;
static volatile bool blocked, asleep, executing;
static volatile uint32_t switches, discarded_requests, discarded_replies, aborted, executed;

/* SET_INTERFACE retires both EP3 directions and resets their toggles. */
static bool retire_dap(void)
{
    const uint32_t mask = (1u << DAP_OUT) | (1u << (16 + (DAP_IN & 15)));
    HPM_USB0->ENDPTFLUSH = mask;
    for (unsigned retry = 0; retry < 4096; ++retry) {
        if (HPM_USB0->ENDPTFLUSH & mask) continue;
        if ((HPM_USB0->ENDPTPRIME | HPM_USB0->ENDPTSTAT) & mask) {
            HPM_USB0->ENDPTFLUSH = mask;
            continue;
        }
        HPM_USB0->ENDPTCOMPLETE = mask;
        dcd_qhd_t *list = (dcd_qhd_t *)(uintptr_t)HPM_USB0->ENDPTLISTADDR;
        for (unsigned i = 2 * DAP_OUT; i <= 2 * DAP_OUT + 1; ++i) {
            list[i].qtd_overlay.token = 0;
            list[i].qtd_overlay.next = USB_SOC_DCD_QTD_NEXT_INVALID;
        }
        __asm volatile("fence iorw,iorw" ::: "memory");
        return !usbd_ep_clear_stall(0, DAP_OUT) && !usbd_ep_clear_stall(0, DAP_IN);
    }
    return false;
}

/* The foreground resets DAP_Data after the previous handler returns. */
bool dm_dap_alt_request(const struct usb_setup_packet *s, uint8_t **data, uint32_t *len)
{
    if (!running || asleep) return false;
    switch (dm_alt_action(s->bmRequestType, s->bRequest, s->wIndex, s->wValue, s->wLength)) {
    case DM_ALT_GET:
        (*data)[0] = setting;
        *len = 1;
        return true;
    case DM_ALT_SET:
        break;
    default:
        return false;
    }
    ++generation;
    dm_online = false;
    blocked = true;
    DAP_TransferAbort = 1;
    dm_release_pins();
    reading = writing = false;
    discarded_requests += received - consumed;
    discarded_replies += produced - sent;
    if (executing) ++aborted;
    received = consumed = produced = sent = queued = 0;
    reset_pending = true;
    if (!retire_dap()) {
        ++transfer_errors;
        return false;
    }
    setting = (uint8_t)s->wValue;
    blocked = false;
    ++switches;
    *len = 0;
    return true;
}

static int dap_status(uint8_t id, struct usb_setup_packet *s, uint8_t **data, uint32_t *len)
{
    if (id || !running || s->bmRequestType != 0xc1 || s->bRequest != 0x36 ||
        s->wIndex != 1 || s->wValue || s->wLength != 48) return -1;
    const uint32_t state[] = {
        0x31504144, generation, setting,
        dm_online | (reset_pending << 1) | (executing << 2) | (blocked << 3) | (dm_port_live << 4),
        received - consumed, produced - sent, switches, discarded_requests,
        discarded_replies, aborted, executed, transfer_errors
    };
    memcpy(*data, state, sizeof state);
    *len = sizeof state;
    return 0;
}

bool mini_dap_idle(void)
{
    return dm_online && !dm_port_live && !setting && !executing && received == sent;
}

static void kick(void)
{
    if (!running || blocked || reset_pending || asleep) return;
    if (!reading && received - consumed < DEPTH) {
        reading = usbd_ep_start_read(0, DAP_OUT, requests[received % DEPTH], 512) == 0;
        if (!reading) ++transfer_errors;
    }
    if (!writing && produced != sent) {
        writing = usbd_ep_start_write(0, DAP_IN, replies[sent % DEPTH], reply_len[sent % DEPTH]) == 0;
        if (!writing) ++transfer_errors;
    }
}
static void out_done(uint8_t id, uint8_t ep, uint32_t n)
{
    (void)id;
    (void)ep;
    if (!reading) return;
    reading = false;
    if (n && n <= 512) {
        if (requests[received % DEPTH][0] == ID_DAP_TransferAbort)
            DAP_TransferAbort = 1;
        else {
            request_len[received % DEPTH] = n;
            received++;
        }
    }
    kick();
}
static void in_done(uint8_t id, uint8_t ep, uint32_t n)
{
    (void)id;
    (void)ep;
    if (!writing) return;
    if (n != reply_len[sent % DEPTH]) ++transfer_errors;
    writing = false;
    sent++;
    kick();
}

void dm_event(uint8_t e)
{
    if (e == USBD_EVENT_RESET || e == USBD_EVENT_DISCONNECTED || e == USBD_EVENT_CONFIGURED) {
        generation++;
        blocked = asleep = false;
        setting = 0;
        DAP_TransferAbort = 1;
        dm_release_pins();
        received = consumed = produced = sent = queued = 0;
        reset_pending = true;
        reading = writing = false;
        running = e == USBD_EVENT_CONFIGURED;
        dm_online = false;
        kick();
    } else if (e == USBD_EVENT_SUSPEND) {
        asleep = true;
        dm_online = false;
        DAP_TransferAbort = 1;
        dm_release_pins();
    }
    if (e == USBD_EVENT_RESUME) {
        asleep = false;
        dm_online = running && !blocked && !reset_pending;
    }
    dm_uart_event(e);
}

void dm_register(const char *serial)
{
    static struct usbd_interface iface;
    static struct usbd_endpoint out = {.ep_addr = DAP_OUT, .ep_cb = out_done};
    static struct usbd_endpoint in = {.ep_addr = DAP_IN, .ep_cb = in_done};
    iface.vendor_handler = dap_status;
    dm_serial = serial;
    DAP_Setup();
    usbd_add_interface(0, &iface);
    usbd_add_endpoint(0, &out);
    usbd_add_endpoint(0, &in);
    dm_uart_register();
}
void dm_debug_poll(void)
{
    uint32_t irq = disable_global_irq(CSR_MSTATUS_MIE_MASK);
    if (reset_pending) {
        if (blocked || asleep || !running) goto unlock;
        memset(&DAP_Data, 0, sizeof DAP_Data);
        DAP_TransferAbort = 0;
        DAP_Setup();
        reset_pending = false;
        dm_online = true;
    }
    kick();
    if (!dm_online || consumed == received || produced - sent == DEPTH) goto unlock;
    unsigned index = consumed % DEPTH;
    unsigned epoch = generation;
    bool invalid = false;
    if (requests[index][0] == ID_DAP_QueueCommands && !queued) {
        unsigned end = consumed;
        while (end != received && requests[end % DEPTH][0] == ID_DAP_QueueCommands)
            end++;
        if (end == received) {
            if (received - consumed < DEPTH) goto unlock;
            invalid = true; /* Queue full before Execute. */
        } else
            queued = end - consumed;
    }
    unsigned len = request_len[index];
    memcpy(command, requests[index], len);
    if (queued) {
        command[0] = ID_DAP_ExecuteCommands;
        queued--;
    }
    consumed++;
    executing = true;
    if (!invalid) ++executed;
    kick();
    restore_global_irq(irq);
    dm_last_service = dm_cycles();
    uint32_t response = 0;
    if (!invalid && epoch == generation && dm_online && dm_valid_command(command, len)) {
        response = DAP_ExecuteCommand(command, result) & 0xffffu;
    }
    if (!response || response > 512) {
        result[0] = ID_DAP_Invalid;
        response = 1;
    }
    irq = disable_global_irq(CSR_MSTATUS_MIE_MASK);
    executing = false;
    if (epoch == generation && running) {
        memcpy(replies[produced % DEPTH], result, response);
        reply_len[produced % DEPTH] = response;
        produced++;
        kick();
    } else
        dm_release_pins();
unlock:
    restore_global_irq(irq);
}
