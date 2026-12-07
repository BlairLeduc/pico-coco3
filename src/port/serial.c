/* serial.c — the RS-232 pak's line on UART0 (serial.h, CoCo §12.11). */

#include "serial.h"

#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/sync.h"
#include "hardware/uart.h"

#include "log.h"

#define SERIAL_UART    uart0
#define SERIAL_TX_PIN  0u        /* hardware-notes.md §1.1 */
#define SERIAL_RX_PIN  1u
#define SERIAL_RING    1024u     /* half a second at 19,200 baud */
#define RING_MASK      (SERIAL_RING - 1u)
_Static_assert((SERIAL_RING & RING_MASK) == 0, "the serial rings are a power of two");

/* Single producer, single consumer: rx written by core 1's interrupt and
 * read by core 0; tx written by core 0 and read by core 1. */
static uint8_t           s_rx[SERIAL_RING], s_tx[SERIAL_RING];
static volatile uint32_t s_rx_head, s_rx_tail, s_tx_head, s_tx_tail;
static volatile serial_stats_t s_st;

/* The line's format as one word, so that it passes between the cores
 * whole: the rate above bit 8, then the word's bits less 5, the parity
 * (acia_format's 0 to 4) and the stop bit's halves less 2. Core 0 writes
 * s_want (serial_field) and core 1 gives it to the UART (serial_pump),
 * which owns it: the SDK's change of format waits 15 bit times of the
 * old rate, 100 ms at 150 baud, and must not run beside the UART's
 * interrupt. FORMAT_OFF is a rate the UART cannot reach. */
#define FORMAT_OFF 0u
static volatile uint32_t s_want;
static uint32_t s_have;        /* core 1's: the UART's format          */
static uint32_t s_seen;        /* core 0's: the 6551's last format     */
static uint32_t s_min_baud;    /* the UART's least rate, set at init   */

static uint32_t pack(uint32_t baud, unsigned bits, unsigned parity, unsigned stop_halves) {
    return baud << 8 | (bits - 5u) << 5 | parity << 2 | (stop_halves - 2u);
}

static void __not_in_flash_func(serial_irq)(void) {
    uart_hw_t *hw = uart_get_hw(SERIAL_UART);
    /* Received, to the ring; a full ring loses the byte. */
    while (!(hw->fr & UART_UARTFR_RXFE_BITS)) {
        uint32_t dr = hw->dr;
        if (dr & (UART_UARTDR_FE_BITS | UART_UARTDR_PE_BITS | UART_UARTDR_BE_BITS | UART_UARTDR_OE_BITS))
            s_st.errors++;
        uint32_t head = s_rx_head;
        if (head - s_rx_tail >= SERIAL_RING) {
            s_st.rx_lost++;
            continue;
        }
        s_rx[head & RING_MASK] = (uint8_t)dr;
        __dmb();
        s_rx_head = head + 1u;
        s_st.rx++;
    }
    /* The transmit FIFO refilled; with nothing left, its interrupt off,
     * as it stays asserted while the FIFO is below its level. */
    if (hw->imsc & UART_UARTIMSC_TXIM_BITS) {
        uint32_t tail = s_tx_tail, head = s_tx_head;
        __dmb();
        while (tail != head && !(hw->fr & UART_UARTFR_TXFF_BITS)) {
            hw->dr = s_tx[tail++ & RING_MASK];
            s_st.tx++;
        }
        s_tx_tail = tail;
        if (tail == head) hw_clear_bits(&hw->imsc, UART_UARTIMSC_TXIM_BITS);
    }
}

void serial_init(void) {
    s_st.baud = uart_init(SERIAL_UART, 9600u);
    s_have = s_want = pack(9600u, 8u, 0u, 2u);
    /* The divider's integer part is 16 bits (the SDK clamps it there):
     * below clk_peri / (16 x 65535), about 143 baud at 150 MHz, the line
     * would run fast (CoCo §12.11). */
    s_min_baud = (clock_get_hz(clk_peri) + 16u * 65535u - 1u) / (16u * 65535u);
    gpio_set_function(SERIAL_TX_PIN, GPIO_FUNC_UART);
    gpio_set_function(SERIAL_RX_PIN, GPIO_FUNC_UART);
    uart_set_hw_flow(SERIAL_UART, false, false);
    uart_set_fifo_enabled(SERIAL_UART, true);
    irq_set_exclusive_handler(UART0_IRQ, serial_irq);
    irq_set_enabled(UART0_IRQ, true);
    /* The receiver at its FIFO's level, and on its timeout for the bytes
     * left below it. */
    hw_set_bits(&uart_get_hw(SERIAL_UART)->imsc, UART_UARTIMSC_RXIM_BITS | UART_UARTIMSC_RTIM_BITS);
}

/* Core 1: the UART to the 6551's format, packed (above): 5 to 8 bits,
 * parity none, odd, even, mark or space (stick parity), one stop bit or
 * two, for 1.5 too. Its interrupt is held off throughout; others run on
 * through the SDK's busy waits. */
static void set_format(uint32_t f) {
    uint32_t baud = f >> 8;
    unsigned bits = ((f >> 5) & 3u) + 5u, parity = (f >> 2) & 7u, stop_halves = (f & 3u) + 2u;
    uart_parity_t p = parity == 1u ? UART_PARITY_ODD : parity == 2u ? UART_PARITY_EVEN
                    : parity == 3u ? UART_PARITY_ODD : parity == 4u ? UART_PARITY_EVEN
                                   : UART_PARITY_NONE;
    irq_set_enabled(UART0_IRQ, false);
    s_st.baud = uart_set_baudrate(SERIAL_UART, baud);
    uart_set_format(SERIAL_UART, bits, stop_halves > 2u ? 2u : 1u, p);
    /* Mark is a stick 1, EPS clear; space a stick 0, EPS set (the
     * PL011's SPS). */
    hw_write_masked(&uart_get_hw(SERIAL_UART)->lcr_h, parity >= 3u ? UART_UARTLCR_H_SPS_BITS : 0u,
                    UART_UARTLCR_H_SPS_BITS);
    irq_set_enabled(UART0_IRQ, true);
    log_core1("  rs-232       : %lu baud (%lu on the UART), %u bits, parity %s, %s stop\n",
               (unsigned long)baud, (unsigned long)s_st.baud, bits,
               (const char *[]){ "none", "odd", "even", "mark", "space" }[parity],
               stop_halves == 2u ? "1" : stop_halves == 3u ? "1.5" : "2");
}

void serial_pump(void) {
    uart_hw_t *hw = uart_get_hw(SERIAL_UART);
    uint32_t want = s_want;
    if (want != s_have) {
        s_have = want;
        if (want != FORMAT_OFF) set_format(want);
    }
    if (s_tx_tail == s_tx_head || (hw->imsc & UART_UARTIMSC_TXIM_BITS)) return;
    /* The PL011's interrupt comes as the FIFO falls through its level,
     * so the first bytes go in by hand, its own interrupt held off. */
    uint32_t irq = save_and_disable_interrupts();
    uint32_t tail = s_tx_tail, head = s_tx_head;
    __dmb();
    while (tail != head && !(hw->fr & UART_UARTFR_TXFF_BITS)) {
        hw->dr = s_tx[tail++ & RING_MASK];
        s_st.tx++;
    }
    s_tx_tail = tail;
    if (tail != head) hw_set_bits(&hw->imsc, UART_UARTIMSC_TXIM_BITS);
    restore_interrupts(irq);
}

void serial_field(coco3_t *m) {
    const acia_t *a = coco3_serial(m);
    if (!a) {
        /* No pak: the line's bytes go nowhere. */
        s_rx_tail = s_rx_head;
        return;
    }
    uint32_t baud = acia_baud(a);
    unsigned bits, parity, stop;
    acia_format(a, &bits, &parity, &stop);
    uint32_t f = pack(baud, bits, parity, stop);
    if (f != s_seen) {
        s_seen = f;
        if (baud < s_min_baud) {
            log_printf("  rs-232       : %lu baud, below the UART's %lu: the line off\n",
                       (unsigned long)baud, (unsigned long)s_min_baud);
            f = FORMAT_OFF;
        }
        s_want = f;
    }
    if (s_want == FORMAT_OFF) {
        /* Neither way at a rate the UART cannot make. */
        s_rx_tail = s_rx_head;
        while (coco3_serial_get(m) >= 0) {}
        return;
    }
    /* In: as many as the 6551's ring takes; the rest wait. */
    uint32_t tail = s_rx_tail, head = s_rx_head;
    __dmb();
    while (tail != head && coco3_serial_put(m, s_rx[tail & RING_MASK])) tail++;
    __dmb();
    s_rx_tail = tail;
    /* Out: what the guest sent, while the ring has room. */
    head = s_tx_head;
    while (head - s_tx_tail < SERIAL_RING) {
        int c = coco3_serial_get(m);
        if (c < 0) break;
        s_tx[head++ & RING_MASK] = (uint8_t)c;
    }
    __dmb();
    s_tx_head = head;
}

void serial_stats(serial_stats_t *out) {
    out->rx = s_st.rx;
    out->tx = s_st.tx;
    out->rx_lost = s_st.rx_lost;
    out->errors = s_st.errors;
    out->baud = s_st.baud;
}
