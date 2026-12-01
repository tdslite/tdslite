#!/usr/bin/env python3
"""Explicit transactions on a strict (TDS 8.0) connection with the 7.1 login
that tdslite uses. tdslite sends ALL_HEADERS with transaction descriptor 0.

1. What does the server send back for BEGIN TRAN, per login version? (TDS
   7.2+ clients learn the descriptor from an ENVCHANGE type 8.)
2. With a 7.1 login: does a transaction left open across requests work?
3. With a 7.1 login: do transactions within one batch or one procedure work?

Findings (SQL Server 2025):
1. With a 7.1 login, BEGIN TRAN returns a bare DONE: no ENVCHANGE, so no
   descriptor. With a 7.2 or 7.4 login, an ENVCHANGE type 8 carries it.
2. No: after BEGIN TRAN, every request fails with error 3989 ("New request
   is not allowed to start because it should come with valid transaction
   descriptor"), COMMIT and ROLLBACK included, until a reconnect.
3. Yes, including ROLLBACK and XACT_ABORT.

Usage: transactions.py [host] [port]
  TDS_PASSWORD  sa password
  TDS_CA_FILE   CA certificate to verify the server with (optional)
"""
import struct

import response_formats as fm
import tds8_probe as p


def scan(data):
    """ERROR (0xAA) texts and ENVCHANGE (0xE3) types, found by pattern."""
    out = []
    i = 0
    while i < len(data) - 3:
        t = data[i]
        if t == 0xAA:
            ln = struct.unpack_from("<H", data, i + 1)[0]
            num = struct.unpack_from("<i", data, i + 3)[0]
            mlen = struct.unpack_from("<H", data, i + 9)[0]
            msg = data[i + 11:i + 11 + 2 * mlen].decode("utf-16-le", "replace")
            if 0 < ln < 4000 and 0 < mlen < 2000:
                out.append("ERROR %d: %s" % (num, msg))
                i += 3 + ln
                continue
        if t == 0xE3:
            ln = struct.unpack_from("<H", data, i + 1)[0]
            if 0 < ln < 600 and data[i + 3] in range(1, 21):
                out.append("ENVCHANGE type %d" % data[i + 3])
                i += 3 + ln
                continue
        i += 1
    return out


def run(conn, sql):
    conn.sendall(fm.sql_batch(sql, True))
    _, data = p.recv_message(conn)
    found = scan(data)
    print("  %-70s -> %s" % (sql, "; ".join(found) if found else "ok"))
    return data


def main():
    print("### 1. BEGIN TRAN's response, per login version")
    for version, name in ((0x71000001, "7.1"), (0x72090002, "7.2"), (0x74000004, "7.4")):
        conn, _ = fm.connect(True, version)
        conn.sendall(fm.sql_batch("BEGIN TRAN", True))
        _, data = p.recv_message(conn)
        print("  login %s: %s (%s)" % (name, data.hex(), "; ".join(scan(data)) or "no ENVCHANGE"))
        conn.close()

    print("\n### 2. A transaction left open across requests (7.1 login)")
    conn, _ = fm.connect(True, 0x71000001)
    run(conn, "CREATE TABLE #t (a INT)")
    run(conn, "BEGIN TRAN")
    run(conn, "INSERT INTO #t VALUES (1)")
    run(conn, "COMMIT")
    run(conn, "ROLLBACK")
    conn.close()

    print("\n### 3. Transactions within one batch or procedure (7.1 login)")
    conn, _ = fm.connect(True, 0x71000001)
    run(conn, "CREATE TABLE #t (a INT)")
    run(conn, "BEGIN TRAN; INSERT INTO #t VALUES (1); COMMIT")
    run(conn, "BEGIN TRAN; INSERT INTO #t VALUES (2); ROLLBACK")
    run(conn, "SET XACT_ABORT ON; BEGIN TRAN; INSERT INTO #t VALUES (3); SELECT 1/0; COMMIT")
    run(conn, "CREATE PROCEDURE #p AS BEGIN BEGIN TRAN; INSERT INTO #t VALUES (4); COMMIT END")
    run(conn, "EXEC #p")
    conn.sendall(fm.sql_batch("SELECT COUNT(*) + 100 * @@TRANCOUNT FROM #t", True))
    _, data = p.recv_message(conn)
    # The ROW token's INT value: the 4 bytes after the "d1 04" (ROW, length)
    i = data.find(b"\xd1\x04")
    value = struct.unpack_from("<i", data, i + 2)[0] if i != -1 else None
    print("  rows in #t + 100 * @@TRANCOUNT: %s (expected 2)" % value)
    conn.close()


if __name__ == "__main__":
    main()
