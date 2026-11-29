/**
 * _________________________________________________
 * QEMU harness: runs a firmware in QEMU and gives it a
 * "virtual network shield" over its first UART.
 *
 * @file   qemu_netbridge.c
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 *
 * The harness starts QEMU with the given command line, and adds a
 * "-serial tcp:127.0.0.1:<port>" option so the first UART of the
 * machine is connected to the harness. The UART carries a small
 * request/response protocol (see serial_bridge_client.hpp) that the
 * harness turns into a real TCP connection (see
 * ../common/netbridge_proto.h).
 *
 * The boot ROM and the bootloader print text to the same UART before
 * the firmware starts, so everything is ignored until the firmware
 * sends the sync marker (SIM_SYNC_MARKER in the firmware).
 *
 * Log lines are sent with the same protocol and printed to stdout. A
 * line starting with "@@PASS" ends the run with exit code 0, one
 * starting with "@@FAIL" with 1. Other exit codes: 2 usage or setup
 * error, 3 protocol error, 4 QEMU exited, 5 timeout.
 *
 * Usage: qemu_netbridge <timeout_s> <qemu> [qemu args...]
 */

#include "../common/netbridge_proto.h"

#include <poll.h>
#include <signal.h>
#include <sys/wait.h>

static const char sync_marker [] = "@@BRIDGE@@";

static pid_t qemu_pid = -1;

static void stop_qemu(void) {
    if (qemu_pid > 0) {
        kill(qemu_pid, SIGKILL);
        waitpid(qemu_pid, NULL, 0);
        qemu_pid = -1;
    }
}

int main(int argc, char ** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: %s <timeout_s> <qemu> [qemu args...]\n", argv [0]);
        return 2;
    }
    const double timeout_s = atof(argv [1]);

    // Listen on an ephemeral local port for QEMU's serial connection
    int lsock              = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in sa  = {0};
    sa.sin_family          = AF_INET;
    sa.sin_addr.s_addr     = htonl(INADDR_LOOPBACK);
    socklen_t salen        = sizeof(sa);
    if (lsock < 0 || bind(lsock, (struct sockaddr *) &sa, sizeof(sa)) != 0 ||
        listen(lsock, 1) != 0 || getsockname(lsock, (struct sockaddr *) &sa, &salen) != 0) {
        perror("[netbridge] cannot listen");
        return 2;
    }
    char serial_arg [64];
    snprintf(serial_arg, sizeof(serial_arg), "tcp:127.0.0.1:%u", (unsigned) ntohs(sa.sin_port));

    // Start QEMU
    char ** qargv = calloc((size_t) argc + 2, sizeof(char *));
    int n         = 0;
    for (int i = 2; i < argc; i++) {
        qargv [n++] = argv [i];
    }
    qargv [n++] = "-serial";
    qargv [n++] = serial_arg;
    qargv [n]   = NULL;

    qemu_pid    = fork();
    if (qemu_pid < 0) {
        perror("[netbridge] fork");
        return 2;
    }
    if (qemu_pid == 0) {
        execvp(qargv [0], qargv);
        perror("[netbridge] cannot start qemu");
        _exit(127);
    }
    atexit(stop_qemu);

    const double deadline = now_s() + timeout_s;

    // Wait for QEMU to connect
    struct pollfd lp      = {.fd = lsock, .events = POLLIN};
    int uart              = -1;
    while (uart < 0) {
        if (poll(&lp, 1, 200) > 0) {
            uart = accept(lsock, NULL, NULL);
        }
        if (waitpid(qemu_pid, NULL, WNOHANG) == qemu_pid) {
            qemu_pid = -1;
            fprintf(stderr, "[netbridge] qemu exited before connecting\n");
            return 4;
        }
        if (now_s() > deadline) {
            fprintf(stderr, "[netbridge] timeout while waiting for qemu\n");
            return 5;
        }
    }
    close(lsock);
    int one = 1;
    setsockopt(uart, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));

    size_t sync_pos = 0;
    int synced      = 0;
    for (;;) {
        struct pollfd up = {.fd = uart, .events = POLLIN};
        if (poll(&up, 1, 200) > 0) {
            uint8_t buf [4096];
            ssize_t r = recv(uart, buf, sizeof(buf), 0);
            if (r <= 0) {
                fprintf(stderr, "[netbridge] qemu closed the serial connection\n");
                if (exit_code < 0) {
                    exit_code = 4;
                }
                break;
            }
            for (ssize_t i = 0; i < r && exit_code < 0; i++) {
                if (synced) {
                    netbridge_feed(buf [i]);
                    continue;
                }
                // Boot output: show it, and look for the sync marker
                fputc(buf [i], stderr);
                if (buf [i] == (uint8_t) sync_marker [sync_pos]) {
                    synced = sync_marker [++sync_pos] == '\0';
                    if (synced) {
                        fputc('\n', stderr);
                    }
                }
                else {
                    sync_pos = buf [i] == (uint8_t) sync_marker [0] ? 1 : 0;
                }
            }
        }
        // Send the queued reply bytes to the firmware
        while (txq_head != txq_tail) {
            uint8_t b = txq [txq_head++ % sizeof(txq)];
            if (send(uart, &b, 1, MSG_NOSIGNAL) != 1) {
                break;
            }
        }
        if (exit_code >= 0) {
            break;
        }
        if (now_s() > deadline) {
            fprintf(stderr, "[netbridge] timeout after %.0f s\n", timeout_s);
            exit_code = 5;
            break;
        }
    }
    fflush(stdout);
    close_sock();
    return exit_code;
}
