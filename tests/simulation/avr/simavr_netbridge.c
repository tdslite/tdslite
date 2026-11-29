/**
 * _________________________________________________
 * simavr harness: runs an AVR firmware and gives it a
 * "virtual network shield" over USART1.
 *
 * @file   simavr_netbridge.c
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 *
 * USART0 carries a small request/response protocol (see
 * serial_bridge_client.hpp) that the harness turns into a real TCP
 * connection (see ../common/netbridge_proto.h). The firmware asks for
 * at most 64 bytes at a time, so its 64-byte serial receive buffer
 * never overflows.
 *
 * Log lines are sent with the same protocol (boards like the Uno have
 * a single UART) and printed to stdout. A line starting with "@@PASS"
 * ends the run with exit code 0, one starting with "@@FAIL" with 1.
 * Other exit codes: 2 usage, 3 protocol error, 4 firmware stopped or
 * crashed, 5 timeout.
 *
 * Usage: simavr_netbridge <firmware.elf> [mcu] [freq_hz] [timeout_s]
 */

#define _GNU_SOURCE
#include <simavr/avr_uart.h>
#include <simavr/sim_avr.h>
#include <simavr/sim_elf.h>
#include <simavr/sim_irq.h>

#include "../common/netbridge_proto.h"

static avr_t * avr;
static avr_irq_t * uart_in;
static int uart_xon = 1;

static void uart_out_hook(struct avr_irq_t * irq, uint32_t value, void * param) {
    (void) irq, (void) param;
    netbridge_feed((uint8_t) value);
}

static void uart_xon_hook(struct avr_irq_t * irq, uint32_t value, void * param) {
    (void) irq, (void) value, (void) param;
    uart_xon = 1;
}

static void uart_xoff_hook(struct avr_irq_t * irq, uint32_t value, void * param) {
    (void) irq, (void) value, (void) param;
    uart_xon = 0;
}

int main(int argc, char ** argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s <firmware.elf> [mcu] [freq_hz] [timeout_s]\n", argv [0]);
        return 2;
    }
    const char * mcu   = argc > 2 ? argv [2] : "atmega2560";
    uint32_t freq      = argc > 3 ? (uint32_t) strtoul(argv [3], NULL, 10) : 16000000;
    double timeout_s   = argc > 4 ? atof(argv [4]) : 300;

    elf_firmware_t fw;
    memset(&fw, 0, sizeof(fw));
    if (elf_read_firmware(argv [1], &fw) != 0) {
        fprintf(stderr, "cannot read firmware %s\n", argv [1]);
        return 2;
    }
    avr = avr_make_mcu_by_name(mcu);
    if (!avr) {
        fprintf(stderr, "unknown mcu %s\n", mcu);
        return 2;
    }
    avr_init(avr);
    avr->frequency = freq;
    avr_load_firmware(avr, &fw);

    // Don't let simavr print the (binary) UART traffic
    uint32_t flags = 0;
    avr_ioctl(avr, AVR_IOCTL_UART_GET_FLAGS('0'), &flags);
    flags &= ~AVR_UART_FLAG_STDIO;
    avr_ioctl(avr, AVR_IOCTL_UART_SET_FLAGS('0'), &flags);

    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_OUTPUT),
                            uart_out_hook, NULL);
    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_OUT_XON),
                            uart_xon_hook, NULL);
    avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_OUT_XOFF),
                            uart_xoff_hook, NULL);
    uart_in               = avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_INPUT);

    const double deadline = now_s() + timeout_s;
    unsigned long iter    = 0;
    for (;;) {
        int state = avr_run(avr);
        if (state == cpu_Done || state == cpu_Crashed) {
            fprintf(stderr, "[netbridge] cpu %s\n", state == cpu_Done ? "done" : "crashed");
            if (exit_code < 0) {
                exit_code = 4;
            }
            break;
        }
        // Feed queued reply bytes while the UART input FIFO has room
        while (uart_xon && txq_head != txq_tail) {
            avr_raise_irq(uart_in, txq [txq_head++ % sizeof(txq)]);
        }
        if (exit_code >= 0) {
            break;
        }
        if ((++iter & 0xfffff) == 0 && now_s() > deadline) {
            fprintf(stderr, "[netbridge] timeout after %.0f s\n", timeout_s);
            exit_code = 5;
            break;
        }
    }
    fflush(stdout);
    close_sock();
    return exit_code;
}
