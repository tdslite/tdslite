#!/usr/bin/env python3
"""Does SQL Server accept a TDS packet that is split over several TLS records
on a strict connection? Each sendall() on an SSL socket is (at least) one
TLS record.

Finding (SQL Server 2025): no. Wherever the packet is split (inside the
header, right after it, or in the data), the server closes the connection.
So tdslite writes each TDS packet in one piece, and the TLS client must put
it into one record.

Usage: tls_records.py [host] [port]
  TDS_PASSWORD  sa password
  TDS_CA_FILE   CA certificate to verify the server with (optional)
"""
import response_formats as fm
import tds8_probe as p

SQL = "SELECT 1 AS one -- " + "x" * 200


def run(name, cuts):
    conn, _ = fm.connect(True, 0x71000001)
    packet = fm.sql_batch(SQL, True)
    pieces, last = [], 0
    for c in cuts + [len(packet)]:
        pieces.append(packet[last:c])
        last = c
    try:
        for piece in pieces:
            conn.sendall(piece)
        _, data = p.recv_message(conn)
        fits, res = fm.decode(data)
        outcome = "OK, %d bytes back" % len(data)
    except Exception as e:
        outcome = "%s: %s" % (type(e).__name__, e)
    conn.close()
    print("%-48s records %-18s -> %s" % (name, [len(x) for x in pieces], outcome))


run("one record", [])
run("header in its own record", [8])
run("header + 22 bytes, then the rest", [30])
run("split in the middle of the data", [150])
run("split inside the header", [4])
