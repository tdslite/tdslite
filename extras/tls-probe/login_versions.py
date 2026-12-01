#!/usr/bin/env python3
"""For each LOGIN7 TDS version, plaintext vs strict (TDS 8.0): what the server
says it negotiated (LOGINACK, sys.dm_exec_connections.protocol_version), and
which message framing it then wants: with or without ALL_HEADERS, and 4- or
8-byte DONE row counts.

Finding (SQL Server 2025): a strict connection is recorded as protocol 8.0
whatever version the login asks for, and after the login, it needs the TDS
7.2+ framing (ALL_HEADERS, else error 4009; 8-byte DONE row counts), even
with a 7.1 login. The login response itself still has a 7.1 DONE.

Usage: login_versions.py [host] [port]
  TDS_PASSWORD  sa password
  TDS_CA_FILE   CA certificate to verify the server with (optional)
"""
import re
import struct

import tds8_probe as p  # noqa: E402

VERSIONS = [
    (0x70000000, "7.0"),
    (0x71000001, "7.1"),
    (0x72090002, "7.2"),
    (0x730B0003, "7.3B"),
    (0x74000004, "7.4"),
]

QUERY = ("SELECT 'PV=' + CONVERT(varchar(20), CONVERT(varbinary(4), protocol_version), 2)"
         " + ' ENC=' + encrypt_option + ' AUTH=' + auth_scheme"
         " FROM sys.dm_exec_connections WHERE session_id = @@SPID")

ALL_HEADERS = struct.pack("<IIHQI", 22, 18, 2, 0, 1)


def batch(sql, with_headers):
    payload = (ALL_HEADERS if with_headers else b"") + sql.encode("utf-16-le")
    return p.tds_packet(0x01, payload)


def summarize(data):
    errs = []
    i = data.find(b"\xaa")
    while i != -1 and i + 9 < len(data):
        (length,) = struct.unpack("<H", data[i + 1:i + 3])
        body = data[i + 3:i + 3 + length]
        if len(body) >= 8:
            number = struct.unpack("<I", body[:4])[0]
            if number in (4009, 102, 4002, 4005):
                errs.append(number)
        break
    m = re.search(r"PV=([0-9A-F]{8}) ENC=([A-Z]+) AUTH=([A-Z]+)",
                  data.decode("utf-16-le", "replace") + data[1:].decode("utf-16-le", "replace"))
    # Final DONE: 9 bytes (4-byte row count) or 13 bytes (8-byte row count)
    done = "?"
    if len(data) >= 13 and data[-13] == 0xFD:
        done = "8-byte"
    elif len(data) >= 9 and data[-9] == 0xFD:
        done = "4-byte"
    row = m.group(0) if m else "-"
    return row, done, errs


def run(strict, version, vname):
    try:
        conn, _ = p.open_connection(strict, True)
        with conn:
            conn.sendall(p.tds_packet(p.MSG_LOGIN7, p.login7_payload(version)))
            _, data = p.recv_message(conn)
            ok, desc = p.describe_login_response(data)
            ack = re.search(r"LOGINACK tds=(0x[0-9a-f]+)", desc)
            ack = ack.group(1) if ack else desc
            out = []
            for hdr in (False, True):
                conn.sendall(batch(QUERY, hdr))
                _, resp = p.recv_message(conn)
                row, done, errs = summarize(resp)
                out.append("%s: %s, DONE %s%s" % ("hdrs" if hdr else "no-hdrs", row, done,
                                                  " ERR %s" % errs if errs else ""))
    except Exception as e:
        ack, out = "%s: %s" % (type(e).__name__, e), []
    print("%-9s login %-4s ack=%-10s | %s" % ("strict" if strict else "plain", vname, ack,
                                             " | ".join(out)))


if __name__ == "__main__":
    for strict in (False, True):
        for v, n in VERSIONS:
            run(strict, v, n)
