#include <string.h>
#include "board.h"
#include "hpm_mcan_drv.h"
#include "hpm_mchtmr_drv.h"
#include "usb_config.h"
#include "bridge.h"
#include "mini.h"
#include "probe.h"

#define CAN_PORT BOARD_APP_CAN_BASE
ATTR_PLACE_AT(".ahb_sram") static uint32_t message_ram[8192 / 4];
static struct bridge bus;

void usb_init_bridge(struct bridge *b);
void usb_poll(uint32_t now);

void can_stop(void)
{
    board_can_drive(false);
    /* CCE after INIT resets FIFO indices, pending TX requests and event FIFO. */
    (void)mcan_begin_reconfig(CAN_PORT);
    mcan_deinit(CAN_PORT);
}

static mcan_bit_timing_param_t timing(struct timing t)
{
    return (mcan_bit_timing_param_t){
        .prescaler = t.brp, .num_seg1 = t.seg1, .num_seg2 = t.seg2, .num_sjw = t.sjw};
}

bool can_start(const struct bridge *b)
{
    mcan_config_t cfg;
    mcan_get_default_config(CAN_PORT, &cfg);
    const bool loop = (b->mode & GS_LOOP) != 0;
    cfg.mode = loop                    ? mcan_mode_loopback_internal
               : (b->mode & GS_LISTEN) ? mcan_mode_listen_only
                                       : mcan_mode_normal;
    cfg.use_lowlevel_timing_setting = true;
    cfg.enable_canfd = (b->mode & GS_FD) != 0;
    cfg.can_timing = timing(b->nom);
    cfg.canfd_timing = timing(b->data);
    cfg.enable_tdc = cfg.canfd_timing.enable_tdc = cfg.enable_canfd && !loop;
    cfg.tdc_config.ssp_offset = (b->data.seg1 + 1) * b->data.brp;

    mcan_ram_config_t *r = &cfg.ram_config;
    mcan_get_default_ram_config(CAN_PORT, r, true);
    r->std_filter_elem_count = r->ext_filter_elem_count = 1;
    r->rxfifos[0].elem_count = 64;
    r->rxfifos[1].enable = false;
    r->enable_rxbuf = false;
    r->txbuf_dedicated_txbuf_elem_count = 0;
    r->txbuf_fifo_or_queue_elem_count = TX_DEPTH;
    r->txfifo_or_txqueue_mode = MCAN_TXBUF_OPERATION_MODE_FIFO;
    r->enable_tx_evt_fifo = true;
    r->tx_evt_fifo_elem_count = TX_DEPTH;
    if (mcan_init(CAN_PORT, &cfg, b->clock) != status_success) return false;
    if (!loop) board_can_drive(true);
    return true;
}

bool can_submit(const struct message *m, uint8_t marker)
{
    mcan_tx_frame_t tx = {0};
    tx.use_ext_id = !!(m->id & ID_EXT);
    if (tx.use_ext_id)
        tx.ext_id = m->id & 0x1fffffffu;
    else
        tx.std_id = m->id & 0x7ff;
    tx.rtr = !!(m->id & ID_RTR);
    tx.canfd_frame = !!(m->flags & FLAG_FD);
    tx.bitrate_switch = !!(m->flags & FLAG_BRS);
    tx.error_state_indicator = !!(m->flags & FLAG_ESI);
    tx.dlc = m->dlc;
    tx.event_fifo_control = true;
    tx.message_marker_l = marker;
    memcpy(tx.data_8, m->data, payload_size(m));
    return mcan_transmit_via_txfifo_nonblocking(CAN_PORT, &tx, NULL) == status_success;
}

/* Limit each pass to four TX and four RX events. */
static void poll_can(uint32_t now)
{
    uint32_t ir = mcan_get_interrupt_flags(CAN_PORT);
    if (ir & MCAN_INT_TX_EVT_FIFO_EVT_LOST) {
        bridge_fail(&bus, EVENT_LOST);
        return;
    }
    if (ir & MCAN_INT_RXFIFO0_MSG_LOST) {
        mcan_clear_interrupt_flags(CAN_PORT, MCAN_INT_RXFIFO0_MSG_LOST);
        bus.overflow = true;
        ++bus.stats.hw_overrun;
    }
    mcan_tx_event_fifo_elem_t e;
    for (unsigned i = 0; i < 4 && mcan_read_tx_evt_fifo(CAN_PORT, &e) == status_success; ++i) {
        if (e.event_type != 1 && e.event_type != 2)
            bridge_fail(&bus, BAD_EVENT);
        else
            bridge_complete(&bus, e.message_marker, now);
        if (!bus.running) return;
    }
    mcan_error_count_t counters;
    mcan_protocol_status_t status;
    mcan_get_error_counter(CAN_PORT, &counters);
    if (mcan_get_protocol_status(CAN_PORT, &status) == status_success) {
        /* During recovery INIT clears before BO. */
        enum bus_state state = ACTIVE;
        if (status.in_bus_off_state) {
            state = (CAN_PORT->CCCR & MCAN_CCCR_INIT_MASK) ? BUS_OFF : REJOINING;
        } else if (status.in_error_passive_state) {
            state = PASSIVE;
        } else if (status.in_warning_state) {
            state = WARNING;
        }
        bridge_status(&bus, state, counters.receive_error_count, counters.transmit_error_count);
    }
    if (!bus.running) return;
    mcan_rx_message_t rx;
    for (unsigned i = 0; i < 4 && mcan_read_rxfifo(CAN_PORT, 0, &rx) == status_success; ++i) {
        struct message m = {.id = rx.use_ext_id ? ID_EXT | rx.ext_id : rx.std_id, .dlc = rx.dlc};
        if (rx.rtr) m.id |= ID_RTR;
        if (rx.canfd_frame) {
            m.flags =
                FLAG_FD | (rx.bitrate_switch ? FLAG_BRS : 0) | (rx.error_state_indicator ? FLAG_ESI : 0);
        }
        memcpy(m.data, rx.data_8, payload_size(&m));
        bridge_rx(&bus, &m);
    }
}

static uint32_t ticks_per_ms;
void dm_service(void)
{
    uint32_t now = (uint32_t)(mchtmr_get_count(HPM_MCHTMR) / ticks_per_ms);
    uint32_t irq = disable_global_irq(CSR_MSTATUS_MIE_MASK);
    if (bus.running) {
        poll_can(now);
        bridge_tick(&bus, now);
    }
    usb_poll(now);
    mini_service(now, &bus);
    dm_uart_poll();
    restore_global_irq(irq);
}

int main(void)
{
    board_init();
    mini_init();
    uint32_t hz = board_init_can_clock(CAN_PORT);
    ticks_per_ms = clock_get_frequency(clock_mchtmr0) / 1000;
    mcan_msg_buf_attr_t ram = {.ram_base = (uint32_t)message_ram, .ram_size = sizeof message_ram};
    if (!hz || !ticks_per_ms || mcan_set_msg_buf_attr(CAN_PORT, &ram) != status_success) {
        return 1;
    }
    bridge_init(&bus, hz);
    board_init_usb((USB_Type *)CONFIG_HPM_USBD_BASE);
    intc_set_irq_priority(CONFIG_HPM_USBD_IRQn, 1);
    usb_init_bridge(&bus);
    for (;;) {
        dm_service();
        dm_debug_poll();
        mini_background();
    }
}
