/**
 * _________________________________________________
 * Host side of the serial bridge protocol, shared by the
 * simulation harnesses (simavr_netbridge, qemu_netbridge).
 *
 * @file   netbridge_proto.h
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 *
 * Turns the request/response protocol spoken by the firmware (see
 * serial_bridge_client.hpp) into a real TCP connection. The firmware
 * asks for at most 64 bytes at a time; the harness buffers everything
 * else, like a W5100 would.
 *
 * Log lines are sent with the same protocol and printed to stdout. A
 * line starting with "@@PASS" sets exit_code to 0, one starting with
 * "@@FAIL" to 1. An unknown command sets it to 3.
 *
 * Usage: feed every byte the firmware sends to netbridge_feed(), and
 * send the bytes queued in txq (txq_head .. txq_tail) to the firmware.
 *
 * Meant to be included by a single translation unit.
 */

#ifndef TDSL_SIM_NETBRIDGE_PROTO_H
#define TDSL_SIM_NETBRIDGE_PROTO_H

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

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

static int sock = -1;

// TCP receive buffer (bytes received from the server, not yet read by the AVR)
static uint8_t rxbuf [1 << 20];
static size_t rx_head, rx_tail;

// Bytes to send to the AVR
static uint8_t txq [1024];
static size_t txq_head, txq_tail;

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

/**
 * Process a byte sent by the firmware
 */
static void netbridge_feed(uint8_t value) {
    if (cmd_len < sizeof(cmd)) {
        cmd [cmd_len++] = value;
    }
    size_t need = command_length();
    if (need && cmd_len >= need) {
        handle_command();
        cmd_len = 0;
    }
}

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double) ts.tv_sec + (double) ts.tv_nsec / 1e9;
}

#endif
