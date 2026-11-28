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
 * connection. The firmware asks for at most 64 bytes at a time, so its
 * 64-byte serial receive buffer never overflows; the harness buffers
 * everything else, like a W5100 would.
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
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <simavr/avr_uart.h>
#include <simavr/sim_avr.h>
#include <simavr/sim_elf.h>
#include <simavr/sim_irq.h>

// ---- Protocol (must match serial_bridge_client.hpp) ----------------------------
enum {
    CMD_CONNECT   = 'C', // u16 port, u8 len, host[len]  -> u8 ok
    CMD_WRITE     = 'W', // u16 len, data[len]           -> u8 ok
    CMD_AVAILABLE = 'A', //                              -> u16 count
    CMD_READ      = 'R', // u8 max (<= 64)               -> u8 n, data[n]
    CMD_STOP      = 'S', //                              -> u8 ok
    CMD_CONNECTED = 'K', //                              -> u8 connected
    CMD_LOG       = 'L', // u8 len, text[len]            -> (no reply)
};

static avr_t * avr;
static avr_irq_t * uart_in;
static int sock = -1;

// TCP receive buffer (bytes received from the server, not yet read by the AVR)
static uint8_t rxbuf [1 << 20];
static size_t rx_head, rx_tail;

// Bytes to send to the AVR
static uint8_t txq [1024];
static size_t txq_head, txq_tail;
static int uart_xon = 1;

// Command parser state
static uint8_t cmd [3 + 65536];
static size_t cmd_len;

static int exit_code = -1;

static void reply(const uint8_t * b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        txq [txq_tail++ % sizeof(txq)] = b [i];
    }
}

static void reply_u8(uint8_t v) {
    reply(&v, 1);
}

static void close_sock(void) {
    if (sock >= 0) {
        close(sock);
        sock = -1;
    }
}

static void pump_socket(void) {
    if (sock < 0) {
        return;
    }
    for (;;) {
        size_t used = rx_tail - rx_head;
        if (used == sizeof(rxbuf)) {
            return;
        }
        uint8_t tmp [4096];
        size_t want = sizeof(rxbuf) - used < sizeof(tmp) ? sizeof(rxbuf) - used : sizeof(tmp);
        ssize_t r   = recv(sock, tmp, want, MSG_DONTWAIT);
        if (r > 0) {
            for (ssize_t i = 0; i < r; i++) {
                rxbuf [rx_tail++ % sizeof(rxbuf)] = tmp [i];
            }
            continue;
        }
        if (r == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) {
            fprintf(stderr, "[netbridge] peer closed connection\n");
            close_sock();
        }
        return;
    }
}

static int do_connect(const char * host, uint16_t port) {
    close_sock();
    rx_head = rx_tail = 0;
    char portstr [8];
    snprintf(portstr, sizeof(portstr), "%u", port);
    struct addrinfo hints = {0}, *res = NULL;
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, portstr, &hints, &res) != 0) {
        fprintf(stderr, "[netbridge] cannot resolve %s\n", host);
        return 0;
    }
    for (struct addrinfo * ai = res; ai; ai = ai->ai_next) {
        int s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s < 0) {
            continue;
        }
        if (connect(s, ai->ai_addr, ai->ai_addrlen) == 0) {
            int one = 1;
            setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
            sock = s;
            break;
        }
        close(s);
    }
    freeaddrinfo(res);
    fprintf(stderr, "[netbridge] connect %s:%u -> %s\n", host, port,
            sock >= 0 ? "ok" : "failed");
    return sock >= 0;
}

// Returns the full length of the command in cmd[], or 0 if incomplete
static size_t command_length(void) {
    if (cmd_len == 0) {
        return 0;
    }
    switch (cmd [0]) {
        case CMD_CONNECT:
            return cmd_len >= 4 ? 4 + cmd [3] : 0;
        case CMD_LOG:
            return cmd_len >= 2 ? 2 + cmd [1] : 0;
        case CMD_WRITE:
            return cmd_len >= 3 ? 3 + (cmd [1] | (cmd [2] << 8)) : 0;
        case CMD_READ:
            return 2;
        default:
            return 1;
    }
}

static void handle_command(void) {
    switch (cmd [0]) {
        case CMD_CONNECT: {
            char host [256];
            memcpy(host, cmd + 4, cmd [3]);
            host [cmd [3]] = '\0';
            reply_u8(do_connect(host, (uint16_t) (cmd [1] | (cmd [2] << 8))));
        } break;
        case CMD_WRITE: {
            size_t n = (size_t) (cmd [1] | (cmd [2] << 8)), off = 0;
            while (sock >= 0 && off < n) {
                ssize_t w = send(sock, cmd + 3 + off, n - off, MSG_NOSIGNAL);
                if (w <= 0) {
                    close_sock();
                    break;
                }
                off += (size_t) w;
            }
            reply_u8(off == n);
        } break;
        case CMD_AVAILABLE: {
            pump_socket();
            size_t avail = rx_tail - rx_head;
            if (avail > 0xffff) {
                avail = 0xffff;
            }
            uint8_t r [2] = {(uint8_t) avail, (uint8_t) (avail >> 8)};
            reply(r, 2);
        } break;
        case CMD_READ: {
            pump_socket();
            size_t n = rx_tail - rx_head;
            if (n > cmd [1]) {
                n = cmd [1];
            }
            reply_u8((uint8_t) n);
            for (size_t i = 0; i < n; i++) {
                reply_u8(rxbuf [rx_head++ % sizeof(rxbuf)]);
            }
        } break;
        case CMD_STOP:
            close_sock();
            reply_u8(1);
            break;
        case CMD_CONNECTED:
            pump_socket();
            reply_u8(sock >= 0 || rx_tail != rx_head);
            break;
        case CMD_LOG: {
            const char * text = (const char *) cmd + 2;
            const size_t len  = cmd [1];
            fwrite(text, 1, len, stdout);
            fputc('\n', stdout);
            fflush(stdout);
            if (len >= 6 && strncmp(text, "@@PASS", 6) == 0) {
                exit_code = 0;
            }
            else if (len >= 6 && strncmp(text, "@@FAIL", 6) == 0) {
                exit_code = 1;
            }
        } break;
        default:
            fprintf(stderr, "[netbridge] unknown command 0x%02x\n", cmd [0]);
            exit_code = 3;
            break;
    }
}

static void uart_out_hook(struct avr_irq_t * irq, uint32_t value, void * param) {
    (void) irq, (void) param;
    if (cmd_len < sizeof(cmd)) {
        cmd [cmd_len++] = (uint8_t) value;
    }
    size_t need = command_length();
    if (need && cmd_len >= need) {
        handle_command();
        cmd_len = 0;
    }
}

static void uart_xon_hook(struct avr_irq_t * irq, uint32_t value, void * param) {
    (void) irq, (void) value, (void) param;
    uart_xon = 1;
}

static void uart_xoff_hook(struct avr_irq_t * irq, uint32_t value, void * param) {
    (void) irq, (void) value, (void) param;
    uart_xon = 0;
}

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double) ts.tv_sec + (double) ts.tv_nsec / 1e9;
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
