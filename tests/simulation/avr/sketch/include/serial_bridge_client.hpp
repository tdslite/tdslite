/**
 * _________________________________________________
 * EthernetClient-compatible client that tunnels a TCP
 * connection over a serial port to simavr_netbridge.
 *
 * @file   serial_bridge_client.hpp
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 *
 * Request/response protocol (little endian). The device always asks
 * for at most 64 bytes, so the 64-byte serial receive buffer cannot
 * overflow while tdslite sleeps between polls.
 *
 *   'C' u16 port, u8 len, host[len]  -> u8 ok
 *   'W' u16 len, data[len]           -> u8 ok
 *   'A'                              -> u16 bytes available
 *   'R' u8 max                       -> u8 n, data[n]
 *   'S'                              -> u8 ok
 *   'K'                              -> u8 connected
 *   'L' u8 len, text[len]            -> (no reply; harness prints it)
 *
 * Everything, including log output, goes over one UART, because boards
 * like the Uno only have one.
 */

#ifndef TDSL_SIM_SERIAL_BRIDGE_CLIENT_HPP
#define TDSL_SIM_SERIAL_BRIDGE_CLIENT_HPP

#include <Arduino.h>
#include <IPAddress.h>

struct serial_bridge_client {
    explicit serial_bridge_client(HardwareSerial & port = Serial) : port(port) {}

    /**
     * Print a line on the harness' stdout
     */
    static void log(const char * text, HardwareSerial & port = Serial) {
        const size_t len = strlen(text);
        port.write('L');
        port.write(static_cast<uint8_t>(len > 255 ? 255 : len));
        port.write(reinterpret_cast<const uint8_t *>(text), len > 255 ? 255 : len);
    }

    int connect(const char * host, uint16_t p) {
        const size_t len = strlen(host);
        if (len > 255) {
            return -1;
        }
        port.write('C');
        write_u16(p);
        port.write(static_cast<uint8_t>(len));
        port.write(reinterpret_cast<const uint8_t *>(host), len);
        remote_port = p;
        return read_u8() == 1 ? 1 : -1;
    }

    size_t write(const uint8_t * buf, size_t len) {
        size_t done = 0;
        while (done < len) {
            const uint16_t chunk =
                static_cast<uint16_t>((len - done) > 0xffff ? 0xffff : (len - done));
            port.write('W');
            write_u16(chunk);
            port.write(buf + done, chunk);
            if (read_u8() != 1) {
                break;
            }
            done += chunk;
        }
        return done;
    }

    int available() {
        port.write('A');
        const int lo = read_u8();
        const int hi = read_u8();
        return (lo < 0 || hi < 0) ? 0 : (lo | (hi << 8));
    }

    /**
     * @returns number of bytes read, -1 if no data is available,
     *          0 if the connection is closed
     */
    int read(uint8_t * buf, size_t len) {
        const uint8_t want = static_cast<uint8_t>(len > k_max_read ? k_max_read : len);
        port.write('R');
        port.write(want);
        const int n = read_u8();
        if (n < 0) {
            return 0;
        }
        for (int i = 0; i < n; i++) {
            const int c = read_u8();
            if (c < 0) {
                return 0;
            }
            buf [i] = static_cast<uint8_t>(c);
        }
        if (n == 0) {
            return connected() ? -1 : 0;
        }
        return n;
    }

    void flush() {
        port.flush();
    }

    void stop() {
        port.write('S');
        (void) read_u8();
    }

    bool connected() {
        port.write('K');
        return read_u8() == 1;
    }

    // Only used by TDSL_DEBUG_PRINTLN
    IPAddress remoteIP() {
        return IPAddress(0, 0, 0, 0);
    }

    uint16_t remotePort() {
        return remote_port;
    }

private:
    static constexpr size_t k_max_read     = 64;
    static constexpr uint32_t k_timeout_ms = 5000;

    void write_u16(uint16_t v) {
        port.write(static_cast<uint8_t>(v & 0xff));
        port.write(static_cast<uint8_t>(v >> 8));
    }

    // Blocking read of one reply byte, -1 on timeout
    int read_u8() {
        const uint32_t start = millis();
        while (!port.available()) {
            if (millis() - start > k_timeout_ms) {
                return -1;
            }
        }
        return port.read();
    }

    HardwareSerial & port;
    uint16_t remote_port = 0;
};

#endif
