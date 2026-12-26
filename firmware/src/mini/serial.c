#include <string.h>
#include "usbd_core.h"
#include "usb_cdc.h"
#include "hpm_uart_drv.h"
#include "hpm_dmamux_drv.h"
#include "hpm_dmav2_drv.h"
#include "mini.h"
#include "probe.h"
#include "hpm_usb_device.h"
#include "uart_rx.h"
#include "uart_rates.h"

#define RING UART_RX_RING
#define MASK UART_RX_MASK
#define NPORTS 3
#define DMA HPM_HDMA

enum { MAIN, RS485, AUX };
struct port_hw {
    UART_Type *uart;
    clock_name_t clk;
    unsigned rx, tx;
    uint8_t out;
};
static const struct port_hw hw[] = {
    {HPM_UART2, clock_uart2, HPM_DMA_SRC_UART2_RX, HPM_DMA_SRC_UART2_TX, 4},
    {HPM_UART3, clock_uart3, HPM_DMA_SRC_UART3_RX, HPM_DMA_SRC_UART3_TX, 6},
    {HPM_UART5, clock_uart5, HPM_DMA_SRC_UART5_RX, HPM_DMA_SRC_UART5_TX, 8}
};
struct stream {
    struct cdc_line_coding line;
    bool armed, sending, zlp, enabled, driving;
    uint8_t lines;
    struct uart_rx_queue q;
    struct uart_reader reader;
    uint32_t hz, since, pending, started, in_len;
    uint32_t notifications, polls, purges, cancelled, retries, discarded, transient;
    uint32_t rate_since;
    bool defer_rate, overflowed, purge_pending;
    uint32_t fast_purges;
    uint32_t tx, rx, errors, overruns, lost, usb_errors, peak;
};
struct buffers { uint8_t ring[RING], out[512], in[512]; };
USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX static struct buffers buf[NPORTS];
static struct stream ports[NPORTS];
static bool configured, suspended;
static unsigned mps;

static void lines(unsigned i)
{
    if (i == MAIN && ports[i].enabled) {
        mini_write(IOC_PAD_PA10, !(ports[i].lines & 2));
        mini_write(IOC_PAD_PA15, !(ports[i].lines & 1));
    }
}

static void disconnect(unsigned i)
{
    if (i == MAIN) {
        mini_pin_in(IOC_PAD_PA08);
        mini_pin_in(IOC_PAD_PA10);
        mini_pin_in(IOC_PAD_PA15);
        mini_write(IOC_PAD_PA19, false);
    } else if (i == RS485) {
        mini_write(IOC_PAD_PB13, false);
        ports[i].driving = false;
    } else {
        mini_pin_in(IOC_PAD_PA23);
        mini_write(IOC_PAD_PY07, false);
    }
    ports[i].enabled = false;
}

static void connect(unsigned i)
{
    if (i == MAIN) {
        mini_write(IOC_PAD_PA19, true);
        __asm volatile("fence io,io" ::: "memory");
        HPM_IOC->PAD[IOC_PAD_PA08].FUNC_CTL = IOC_PA08_FUNC_CTL_UART2_TXD;
        mini_pin_out(IOC_PAD_PA10, !(ports[i].lines & 2));
        mini_pin_out(IOC_PAD_PA15, !(ports[i].lines & 1));
    } else if (i == RS485) {
        HPM_IOC->PAD[IOC_PAD_PB15].FUNC_CTL = IOC_PB15_FUNC_CTL_UART3_TXD;
    } else {
        mini_write(IOC_PAD_PY07, true);
        __asm volatile("fence io,io" ::: "memory");
        HPM_IOC->PAD[IOC_PAD_PA23].FUNC_CTL = IOC_PA23_FUNC_CTL_UART5_TXD;
    }
    ports[i].enabled = true;
}

static uint32_t divisor[NPORTS], rx_faults[NPORTS];

static bool set_uart_clock(unsigned i, uint32_t baud)
{
    const struct mini_uart_rate *r = mini_rate(baud);
    uint32_t hz = mini_rate_clock(r);
    if (ports[i].hz == hz) return true;
    clk_src_t src = !r ? clk_src_osc24m :
        (r->pll_mhz == 960 ? clk_src_pll0_clk0 : clk_src_pll0_clk2);
    if (clock_set_source_divider(hw[i].clk, src, r ? r->divider : 1) != status_success) return false;
    ports[i].hz = clock_get_frequency(hw[i].clk);
    return ports[i].hz == hz;
}

static bool init_uart(unsigned i, const struct cdc_line_coding *line)
{
    if (!set_uart_clock(i, line->dwDTERate)) return false;
    uart_config_t cfg = {0};
    uart_default_config(hw[i].uart, &cfg);
    cfg.src_freq_in_hz = ports[i].hz;
    cfg.baudrate = line->dwDTERate;
    cfg.word_length = line->bDataBits - 5;
    cfg.parity = line->bParityType;
    cfg.num_of_stop_bits = line->bCharFormat;
    cfg.dma_enable = true;
    cfg.rx_fifo_level = uart_rx_fifo_trg_not_empty;
    cfg.tx_fifo_level = uart_tx_fifo_trg_not_full;
    UART_Type *uart = hw[i].uart;
    if (uart_init(uart, &cfg) != status_success) return false;
    /* Read the divisor during configuration. */
    uint32_t lcr = uart->LCR;
    uart->LCR = lcr | UART_LCR_DLAB_MASK;
    divisor[i] = UART_DLL_DLL_GET(uart->DLL) | (UART_DLM_DLM_GET(uart->DLM) << 8);
    uart->LCR = lcr;
    return divisor[i] != 0;
}

static bool start_dma(unsigned i)
{
    const struct port_hw *p = &hw[i];
    const unsigned rx = 2 * i, tx = rx + 1;
    dma_handshake_config_t r = {0}, t = {0};
    dmamux_config(HPM_DMAMUX, DMA_SOC_CHN_TO_DMAMUX_CHN(DMA, rx), p->rx, true);
    dmamux_config(HPM_DMAMUX, DMA_SOC_CHN_TO_DMAMUX_CHN(DMA, tx), p->tx, true);
    dma_default_handshake_config(DMA, &r);
    r.ch_index = rx;
    r.src = (uint32_t)&p->uart->RBR;
    r.src_fixed = true;
    r.dst = core_local_mem_to_sys_address(0, (uint32_t)buf[i].ring);
    r.dst_fixed = false;
    r.data_width = DMA_TRANSFER_WIDTH_BYTE;
    r.size_in_byte = RING;
    r.en_infiniteloop = true;
    r.interrupt_mask = DMA_INTERRUPT_MASK_ALL;
    dma_default_handshake_config(DMA, &t);
    t.ch_index = tx;
    t.src = core_local_mem_to_sys_address(0, (uint32_t)buf[i].out);
    t.src_fixed = false;
    t.dst = (uint32_t)&p->uart->THR;
    t.dst_fixed = true;
    t.data_width = DMA_TRANSFER_WIDTH_BYTE;
    t.size_in_byte = sizeof buf[i].out;
    t.interrupt_mask = DMA_INTERRUPT_MASK_ALL;
    return dma_setup_handshake(DMA, &r, true) == status_success &&
           dma_setup_handshake(DMA, &t, false) == status_success;
}

static int control(uint8_t bus, struct usb_setup_packet *s, uint8_t **data, uint32_t *len)
{
    (void)bus;
    if (!configured || s->wIndex < 2 || s->wIndex > 6 || (s->wIndex & 1)) return -1;
    unsigned i = s->wIndex / 2 - 1;
    struct stream *p = &ports[i];
    if (s->bmRequestType == 0xa1 && s->bRequest == CDC_REQUEST_GET_LINE_CODING && s->wLength == 7) {
        struct cdc_line_coding current = p->line;
        if (p->defer_rate) current.dwDTERate = 4096;
        memcpy(*data, &current, 7);
        *len = 7;
        return 0;
    }
    if (s->bmRequestType != 0x21) return -1;
    if (s->bRequest == CDC_REQUEST_SET_CONTROL_LINE_STATE && !s->wLength) {
        if (p->reader.present && (p->sending || p->q.queued) &&
            uart_hangup_hint(p->lines, s->wValue & 3, p->overflowed))
            p->purge_pending = true;
        p->lines = s->wValue & 3;
        lines(i);
        return 0;
    }
    if (s->bRequest != CDC_REQUEST_SET_LINE_CODING || s->wLength != 7) return -1;
    struct cdc_line_coding next;
    memcpy(&next, *data, 7);
    if (!mini_rate_allowed(next.dwDTERate, i == RS485)) return -1;
    if (next.bDataBits < 5 || next.bDataBits > 8 || next.bParityType > 4 || next.bCharFormat > 2) return -1;
    /* Coalesce the BOTHER request that precedes Linux custom rates. */
    if (p->defer_rate) {
        if (next.dwDTERate == 4096 && !memcmp((uint8_t *)&p->line + 4, (uint8_t *)&next + 4, 3))
            return 0;
        p->defer_rate = false;
        ++p->transient;
    }
    if (!memcmp(&p->line, &next, 7)) return 0;
    if (p->line.dwDTERate > 4000000 && next.dwDTERate == 4096 &&
        !memcmp((uint8_t *)&p->line + 4, (uint8_t *)&next + 4, 3) &&
        !p->pending && !p->started && !p->driving) {
        p->defer_rate = true;
        p->rate_since = mini_uptime();
        return 0;
    }
    if (p->pending || p->started || p->driving) return -1;
    if (!init_uart(i, &next)) {
        (void)init_uart(i, &p->line);
        return -1;
    }
    p->line = next;
    return 0;
}

static void out_done(uint8_t bus, uint8_t ep, uint32_t n)
{
    (void)bus;
    struct stream *p = &ports[(ep - 4) / 2];
    p->armed = false;
    if (n > mps) ++p->usb_errors;
    else if (p->enabled) p->pending = n;
    else p->lost += n;
}
static void in_done(uint8_t bus, uint8_t ep, uint32_t n)
{
    (void)bus;
    struct stream *p = &ports[((ep & 15) - 4) / 2];
    if (n != p->in_len) ++p->usb_errors;
    p->rx += n;
    p->reader.last_ms = mini_uptime();
    p->sending = false;
    p->zlp = n && n == mps;
}

static bool ready[NPORTS];
void mini_uart_diag(uint8_t *data, unsigned i)
{
    uint32_t osr = UART_OSCR_OSC_GET(hw[i].uart->OSCR);
    uint32_t hz = clock_get_frequency(hw[i].clk);
    uint32_t scale = osr * divisor[i];
    uint32_t words[] = {0x31524155, ports[i].line.dwDTERate, hz, osr, divisor[i],
                        scale ? (hz + scale / 2) / scale : 0, rx_faults[i], 0};
    memcpy(data, words, sizeof words);
}

#define IN_BIT(ep) (1u << (16 + (ep)))
#define READER_BITS (IN_BIT(4) | IN_BIT(5) | IN_BIT(6) | IN_BIT(7) | IN_BIT(8) | IN_BIT(9))

void mini_reader_diag(uint8_t *data, unsigned i, unsigned length)
{
    const struct stream *p = &ports[i];
    const uint32_t words[] = {
        0x31585255, p->reader.present, p->notifications, p->polls, p->purges,
        p->discarded, p->cancelled, p->retries, p->transient, p->q.queued, p->fast_purges
    };
    if (length <= sizeof words) memcpy(data, words, length);
}

/* Cancel this port's bulk IN, giving priority to a completed transfer. */
static bool cancel_input(unsigned i)
{
    struct stream *p = &ports[i];
    unsigned ep = hw[i].out;
    const uint32_t mask = IN_BIT(ep);
    if (!p->sending) return true;
    if (HPM_USB0->ENDPTCOMPLETE & mask) return false;
    HPM_USB0->ENDPTFLUSH = mask;
    for (unsigned tries = 0; tries < 4096; ++tries) {
        if (HPM_USB0->ENDPTFLUSH & mask) continue;
        if ((HPM_USB0->ENDPTPRIME | HPM_USB0->ENDPTSTAT) & mask) {
            HPM_USB0->ENDPTFLUSH = mask;
            continue;
        }
        if (HPM_USB0->ENDPTCOMPLETE & mask) return false;
        dcd_qhd_t *list = (dcd_qhd_t *)(uintptr_t)HPM_USB0->ENDPTLISTADDR;
        dcd_qhd_t *q = &list[2 * ep + 1];
        q->qtd_overlay.token = 0;
        q->qtd_overlay.next = USB_SOC_DCD_QTD_NEXT_INVALID;
        __asm volatile("fence iorw, iorw" ::: "memory");
        p->lost += p->in_len;
        p->discarded += p->in_len;
        ++p->cancelled;
        p->sending = false;
        return true;
    }
    ++p->usb_errors;
    return false;
}

static void discard_input(struct stream *p, uint32_t pos)
{
    uint32_t n = p->q.queued + ((pos - p->q.cursor) & MASK);
    p->lost += n;
    p->discarded += n;
    p->q = (struct uart_rx_queue){.cursor = pos};
    p->overflowed = false;
    p->zlp = false;
}

static void poll_reader(unsigned i, uint32_t now, uint32_t tokens)
{
    struct stream *p = &ports[i];
    unsigned ep = hw[i].out;
    if (tokens & IN_BIT(ep)) ++p->polls;
    if (tokens & IN_BIT(ep + 1)) ++p->notifications;
    if (tokens & (IN_BIT(ep) | IN_BIT(ep + 1))) {
        p->reader.present = true;
        p->reader.last_ms = now;
    }
    if (uart_reader_expired(&p->reader, now, mps == 512) && cancel_input(i)) {
        p->reader.present = false;
        ++p->purges;
    }
}

void dm_uart_event(uint8_t e)
{
    if (e == USBD_EVENT_RESUME) suspended = false;
    if (e == USBD_EVENT_SUSPEND) {
        suspended = true;
        for (unsigned i = 0; i < NPORTS; ++i) {
            struct stream *p = &ports[i];
            disconnect(i);
            p->defer_rate = false;
            p->reader.present = p->overflowed = p->purge_pending = false;
            (void)cancel_input(i);
            p->zlp = false;
            dma_disable_channel(DMA, i * 2 + 1);
            p->lost += p->pending + p->started + p->q.queued;
            p->pending = p->started = p->q.queued = 0;
        }
    }
    if (e != USBD_EVENT_RESET && e != USBD_EVENT_DISCONNECTED && e != USBD_EVENT_CONFIGURED) return;
    configured = e == USBD_EVENT_CONFIGURED;
    suspended = false;
    if (configured) {
        mps = usbd_get_ep_mps(0, CDC_OUT);
        HPM_USB0->ENDPTNAK = READER_BITS;
        HPM_USB0->ENDPTNAKEN |= READER_BITS;
    }
    for (unsigned i = 0; i < NPORTS; ++i) {
        struct stream *p = &ports[i];
        disconnect(i);
        dma_disable_channel(DMA, i * 2);
        dma_disable_channel(DMA, i * 2 + 1);
        p->reader.present = p->defer_rate = false;
        p->overflowed = p->purge_pending = false;
        p->armed = p->sending = p->zlp = false;
        p->pending = p->started = p->q.cursor = p->q.queued = p->lines = 0;
        ready[i] = configured && init_uart(i, &p->line) && start_dma(i);
        if (configured && !ready[i]) ++p->errors;
    }
}

void dm_uart_register(void)
{
    static struct usbd_interface ctrl[NPORTS], data[NPORTS];
    static struct usbd_endpoint wr[NPORTS], rd[NPORTS];
    HPM_IOC->PAD[IOC_PAD_PA09].FUNC_CTL = IOC_PA09_FUNC_CTL_UART2_RXD;
    HPM_IOC->PAD[IOC_PAD_PB14].FUNC_CTL = IOC_PB14_FUNC_CTL_UART3_RXD;
    HPM_IOC->PAD[IOC_PAD_PA22].FUNC_CTL = IOC_PA22_FUNC_CTL_UART5_RXD;
    for (unsigned i = 0; i < NPORTS; ++i) {
        clock_add_to_group(hw[i].clk, 0);
        clock_set_source_divider(hw[i].clk, clk_src_osc24m, 1);
        ports[i].hz = clock_get_frequency(hw[i].clk);
        ports[i].line = (struct cdc_line_coding){.dwDTERate = 115200, .bDataBits = 8};
        ctrl[i].class_interface_handler = control;
        wr[i] = (struct usbd_endpoint){.ep_addr = hw[i].out, .ep_cb = out_done};
        rd[i] = (struct usbd_endpoint){.ep_addr = hw[i].out | 0x80, .ep_cb = in_done};
        usbd_add_interface(0, &ctrl[i]);
        usbd_add_interface(0, &data[i]);
        usbd_add_endpoint(0, &wr[i]);
        usbd_add_endpoint(0, &rd[i]);
    }
}

static void service(unsigned i, uint32_t now)
{
    const struct port_hw *h = &hw[i];
    struct stream *p = &ports[i];
    const unsigned rx = 2 * i, tx = rx + 1;
    const uint32_t pos = (RING - dma_get_remaining_transfer_size(DMA, rx)) & MASK;
    bool valid = i == RS485 || mini_io_ready();
    /* Finish HUPCL cleanup before the next IN. */
    if (p->purge_pending) {
        if (!cancel_input(i)) return;
        discard_input(p, pos);
        ++p->fast_purges;
        p->purge_pending = false;
    }
    if (p->defer_rate && (p->pending || mini_uptime() - p->rate_since >= 2u)) {
        struct cdc_line_coding next = p->line;
        next.dwDTERate = 4096;
        p->defer_rate = false;
        if (init_uart(i, &next)) p->line = next;
        else {
            ++p->errors;
            (void)init_uart(i, &p->line);
        }
    }
    if (!valid && p->enabled) {
        disconnect(i);
        dma_disable_channel(DMA, tx);
        p->lost += p->pending + p->started;
        p->started = p->pending = 0;
        discard_input(p, pos);
    }
    if (!valid) {
        /* Drain USB OUT while the target reference is low. */
        if (p->sending) (void)cancel_input(i);
        p->zlp = false;
        p->q.cursor = pos;
        if (!p->armed) {
            p->armed = usbd_ep_start_read(0, h->out, buf[i].out, mps) == 0;
            if (!p->armed) ++p->usb_errors;
        }
        return;
    }
    if (!p->enabled) {
        p->q.cursor = pos;
        connect(i);
    }
    if (p->started && !dma_channel_is_enable(DMA, tx)) {
        p->tx += p->started;
        p->started = 0;
    }
    const uint32_t lsr = uart_get_status(h->uart);
    if (lsr & UART_LSR_OE_MASK) ++p->overruns;
    if (lsr & (UART_LSR_FE_MASK | UART_LSR_PE_MASK | UART_LSR_ERRF_MASK)) ++rx_faults[i];
    if (p->driving && !p->started && !p->pending && (lsr & uart_stat_transmitter_empty)) {
        mini_write(IOC_PAD_PB13, false);
        p->driving = false;
    }
    if (p->pending && !p->started) {
        if (i == RS485) {
            mini_write(IOC_PAD_PB13, true);
            p->driving = true;
        }
        dma_set_source_address(DMA, tx, core_local_mem_to_sys_address(0, (uint32_t)buf[i].out));
        dma_set_transfer_size(DMA, tx, p->pending);
        p->started = p->pending;
        p->pending = 0;
        dma_enable_channel(DMA, tx);
        mini_uart_lights(i, true, false);
    }
    if (!p->armed && !p->started && !p->pending) {
        p->armed = usbd_ep_start_read(0, h->out, buf[i].out, mps) == 0;
        if (!p->armed) ++p->usb_errors;
    }
    uint32_t err = DMA->INTERRSTS & (3U << rx);
    if (err) { DMA->INTERRSTS = err; ++p->errors; }
    if (!p->reader.present) {
        discard_input(p, pos);
        return;
    }
    if (pos != p->q.cursor) {
        if (!p->q.queued) p->since = now;
        uint32_t lost = uart_rx_advance(&p->q, pos);
        if (lost) p->overflowed = true;
        p->lost += lost;
        if (p->q.queued > p->peak) p->peak = p->q.queued;
        mini_uart_lights(i, false, true);
    }
    if (p->sending || (!p->zlp && (!p->q.queued || (p->q.queued < mps && now - p->since < 60000)))) return;
    uint32_t n = p->q.queued > mps ? mps : p->q.queued;
    uint32_t head = (p->q.cursor - p->q.queued) & MASK;
    uint32_t first = RING - head;
    if (first > n) first = n;
    __asm volatile("fence iorw, iorw" ::: "memory");
    memcpy(buf[i].in, buf[i].ring + head, first);
    memcpy(buf[i].in + first, buf[i].ring, n - first);
    __asm volatile("fence iorw, iorw" ::: "memory");
    uint32_t after = (RING - dma_get_remaining_transfer_size(DMA, rx)) & MASK;
    if (!uart_rx_validate(&p->q, after, &p->lost)) {
        p->overflowed = true;
        ++p->retries;
        return;
    }
    if (!usbd_ep_start_write(0, 0x80 | h->out, buf[i].in, n)) {
        p->in_len = n;
        p->sending = true;
        p->zlp = false;
        p->q.queued -= n;
        if (n) p->overflowed = false;
    } else ++p->usb_errors;
}

bool mini_serial_idle(void)
{
    for (unsigned i = 0; i < NPORTS; ++i) {
        const struct stream *p = &ports[i];
        if (p->lines || p->defer_rate || p->driving || p->started || p->pending ||
            p->q.queued || p->sending || p->zlp) return false;
    }
    return true;
}

void dm_uart_poll(void)
{
    if (!configured || suspended) return;
    uint32_t now = read_csr(CSR_MCYCLE);
    uint32_t tokens = HPM_USB0->ENDPTNAK & READER_BITS;
    if (tokens) HPM_USB0->ENDPTNAK = tokens;
    uint32_t ms = mini_uptime();
    for (unsigned i = 0; i < NPORTS; ++i) {
        if (!ready[i]) continue;
        poll_reader(i, ms, tokens);
        service(i, now);
    }
}

void mini_port_stats(uint8_t *data, unsigned i)
{
    struct stream *p = &ports[i];
    const uint32_t values[] = {p->tx, p->rx, p->errors, p->overruns, p->lost, p->usb_errors, p->peak, p->hz};
    memcpy(data, values, sizeof values);
}
