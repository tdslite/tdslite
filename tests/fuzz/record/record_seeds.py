#!/usr/bin/env python3
# ____________________________________________________
# Records seed inputs for the fuzz targets from a real SQL
# Server: runs seed_client through a TCP proxy, and saves
# each response of the server (the bytes from one request
# to the next) as a seed, with the target's option byte.
#
# Usage: record_seeds.py [--host H] [--port P] [--scrub NAME]...
#                        <seed_client> <sa password> <corpus dir>
#
# Responses name the server (INFO and ERROR tokens carry
# @@SERVERNAME), which is often the machine's name: each
# --scrub NAME is replaced, in UTF-16 and in ASCII, any
# case, by a filler of the same length, so every length in
# the packets stays right. The seeds are not written if a
# scrubbed name remains.
#
# Plaintext only: a TLS connection would show the proxy
# nothing but ciphertext.
#
# SPDX-License-Identifier:    MIT
# ____________________________________________________

import argparse
import os
import re
import select
import socket
import subprocess
import sys
import threading


def proxy(listener, server_addr, responses, ready):
    """Relays one connection, collecting the server's responses."""
    ready.set()
    client, _ = listener.accept()
    server = socket.create_connection(server_addr)
    current = bytearray()
    while True:
        readable, _, _ = select.select([client, server], [], [])
        if client in readable:
            data = client.recv(65536)
            if not data:
                break
            if current:
                # A new request: the response to the last one is complete
                responses.append(bytes(current))
                current = bytearray()
            server.sendall(data)
        if server in readable:
            data = server.recv(65536)
            if not data:
                break
            current.extend(data)
            client.sendall(data)
    if current:
        responses.append(bytes(current))
    client.close()
    server.close()


def scrub(data, names):
    """Replaces each name by a filler of the same length."""
    for name in names:
        filler = ("FUZZSERVER" * (len(name) // 10 + 1))[: len(name)]
        for encoding in ("utf-16-le", "ascii"):
            pattern = re.compile(re.escape(name.encode(encoding)), re.IGNORECASE)
            data = pattern.sub(filler.encode(encoding), data)
            if pattern.search(data):
                sys.exit(f"could not scrub {name!r}")
    return data


def main():
    parser = argparse.ArgumentParser(description="Record fuzz seeds from a SQL Server")
    parser.add_argument("seed_client")
    parser.add_argument("password")
    parser.add_argument("corpus")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=1433)
    parser.add_argument("--scrub", action="append", default=[], metavar="NAME")
    args = parser.parse_args()
    seed_client, password, corpus = args.seed_client, args.password, args.corpus
    host, port = args.host, args.port

    listener = socket.socket()
    listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    listener.bind(("127.0.0.1", 0))
    listener.listen(1)
    responses = []
    ready = threading.Event()
    relay = threading.Thread(
        target=proxy, args=(listener, (host, port), responses, ready), daemon=True
    )
    relay.start()
    ready.wait()

    out = subprocess.run(
        [seed_client, str(listener.getsockname()[1]), password],
        capture_output=True,
        text=True,
        check=True,
    )
    relay.join(timeout=10)
    requests = [line.split(" ", 1) for line in out.stdout.splitlines() if line]

    # The first response is the login's
    if len(responses) != len(requests) + 1:
        sys.exit(f"{len(responses)} responses for {len(requests)} requests and the login")
    responses = [scrub(r, args.scrub) for r in responses]
    login, rest = responses[0], responses[1:]

    os.makedirs(os.path.join(corpus, "fuzz_login"), exist_ok=True)
    os.makedirs(os.path.join(corpus, "fuzz_query"), exist_ok=True)
    # Two option bytes (see the targets): plain framing, column names read.
    # fuzz_login: the login response, then a query's
    first_query = rest[0] if rest else b""
    with open(os.path.join(corpus, "fuzz_login", "login"), "wb") as f:
        f.write(b"\x00\x01" + login + first_query)
    # fuzz_query: a SQL batch (0), or an RPC (4: bits 2-3 are 1)
    for (kind, name), response in zip(requests, rest):
        option = b"\x04\x01" if kind == "rpc" else b"\x00\x01"
        with open(os.path.join(corpus, "fuzz_query", name), "wb") as f:
            f.write(option + response)
    print(f"{len(rest)} query seeds and 1 login seed in {corpus}")


if __name__ == "__main__":
    main()
