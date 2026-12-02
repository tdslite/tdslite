---
description: "Run tdslite on any network stack: use an EthernetClient-compatible client, or implement a network backend with five functions on network_io_base."
---

# Write a network backend

tdslite doesn't open network connections itself. It talks through a *backend*,
and you can plug in your own when none of the
[built-in ones](../reference/network-backends.md) fits your network stack.

There are two ways, depending on what your stack looks like.

## Your client looks like Arduino's `EthernetClient`

Many Arduino networking libraries copy the `EthernetClient` interface. If yours
has these members, use it with `tdsl::arduino_driver` as it is:

```c++
struct my_client {
    int connect(const char * host, unsigned short port);
    bool connected();
    int available();
    void flush();
    void stop();
    tdsl::size_t write(const unsigned char * buf, tdsl::size_t len);
    int read(unsigned char * buf, unsigned long amount);
    // Only needed with debug printing on (TDSL_DEBUG_PRINT_ENABLED):
    tdsl::uint16_t remotePort();
    IPAddress remoteIP();
};

tdsl::uint8_t net_buf [768] = {};
tdsl::arduino_driver<my_client> driver{net_buf};
```

If your client has most of these under other names, write a small wrapper class
with these members that calls into it.

## Anything else: implement the backend

A backend is a class that derives from `tdsl::net::network_io_base` and has
five functions: `do_connect`, `do_disconnect`, `do_send` and two `do_recv`.
The library checks at compile time that they exist with the right signatures.

This guide builds a backend on top of four functions of an imaginary network
stack:

```c++
--8<-- "docs/how-to/code/custom_backend.cpp:transport"
```

### 1. Write the class

```c++
--8<-- "docs/how-to/code/custom_backend.cpp:backend"
```

Things that matter:

- **The network buffer.** Set `this->network_buffer` in the constructor. The
  library reads all its data from it.
- **`do_recv` reads exactly.** Both overloads return only after exactly
  `amount` bytes have arrived, or with an error. The one-argument overload
  appends to the network buffer and advances its writer.
- **One write per packet.** Send each packet with a single write where you
  can. On TLS connections this is required: SQL Server drops a strict
  connection when a packet arrives split over several TLS records.
- **Close on error.** After a failed send or receive, close the connection.
  The driver reports `network_error`, and the application reconnects.

### 2. Use it

```c++
--8<-- "docs/how-to/code/custom_backend.cpp:usage"
```

`driver.network()` returns your backend object, if you need to configure it
before connecting.

### 3. Learn from the built-in backends

The [BSD sockets backend](https://github.com/tdslite/tdslite/blob/main/src/tdslite-net/socket/tdsl_netimpl_socket.hpp)
is the closest to this skeleton, with timeouts and retries added. The
[ESP-IDF TLS backend](https://github.com/tdslite/tdslite/blob/main/src/tdslite-net/esp-idf/tdsl_netimpl_esp_tls.hpp)
shows how a backend handles TLS.

## Related

- [The network abstraction](../explanation/network-abstraction.md): why
  tdslite is split this way.
- [Network backends](../reference/network-backends.md)
