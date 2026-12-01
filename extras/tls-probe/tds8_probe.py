#!/usr/bin/env python3
"""
Probe how a SQL Server handles TDS 8.0 ("strict") connections, to settle
the open questions before implementing TLS in tdslite:

  1. Does the server require the "tds/8.0" ALPN protocol? (Not every
     board's TLS client can send ALPN.)
  2. Is PRELOGIN required inside TLS, or can the client go straight to
     LOGIN7? Which ENCRYPTION values does the server accept there?
  3. Which LOGIN7 TDS versions work in strict mode? tdslite sends 7.1.
  4. TLS details that matter for microcontrollers: TLS versions, cipher,
     certificate key size, and whether the server honours the max fragment
     length extension (small TLS receive buffers).

Each case uses a fresh connection. Standard library only (plus the openssl
command line tool for the TLS details).

Usage: tds8_probe.py [host] [port]
  TDS_PASSWORD  sa password
  TDS_CA_FILE   CA certificate to verify the server with (optional)

Finding from running it against SQL Server 2025: logins work in every
combination, but the server then uses the TDS 7.2+ message framing on
strict connections (ALL_HEADERS required, 8-byte DONE row counts). The
probe only checks logins; the other scripts in this directory look at what
happens after the login (see README.md).
"""

import os
import socket
import ssl
import struct
import subprocess
import sys

HOST = sys.argv[1] if len(sys.argv) > 1 else "localhost"
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 1433
USER = os.environ.get("TDS_USER", "sa")
PASSWORD = os.environ.get("TDS_PASSWORD", "2022-tds-lite-test!")
TIMEOUT = 10
# CA certificate to verify the server with; without it, nothing is verified
CA_FILE = os.environ.get("TDS_CA_FILE", "")

TDS_71 = 0x71000001
TDS_74 = 0x74000004
TDS_80 = 0x08000000

MSG_LOGIN7 = 0x10
MSG_PRELOGIN = 0x12

ENCRYPTION_NAMES = {0: "OFF", 1: "ON", 2: "NOT_SUP", 3: "REQ", 8: "STRICT?"}


# ----------------------------------------------------------------------------
# TDS framing


def tds_packet(msg_type, payload):
    # status 0x01: end of message. One packet: the payloads here are small.
    return struct.pack(">BBHHBB", msg_type, 0x01, 8 + len(payload), 0, 1, 0) + payload


def recv_exactly(conn, n):
    buf = b""
    while len(buf) < n:
        chunk = conn.recv(n - len(buf))
        if not chunk:
            raise ConnectionError("connection closed by the server")
        buf += chunk
    return buf


def recv_message(conn):
    """Receive one TDS message (all packets up to end-of-message)."""
    data = b""
    while True:
        header = recv_exactly(conn, 8)
        msg_type, status, length = struct.unpack(">BBH", header[:4])
        data += recv_exactly(conn, length - 8)
        if status & 0x01:
            return msg_type, data


# ----------------------------------------------------------------------------
# PRELOGIN


def prelogin_payload(encryption):
    version = struct.pack(">IH", 0x00080002, 0)  # client version 0.8.2
    options = [(0x00, version), (0x01, bytes([encryption]))]
    table_size = 5 * len(options) + 1
    table, data = b"", b""
    for token, value in options:
        table += struct.pack(">BHH", token, table_size + len(data), len(value))
        data += value
    return table + b"\xff" + data


def parse_prelogin(data):
    result, i = {}, 0
    while i < len(data) and data[i] != 0xFF:
        token, offset, length = struct.unpack(">BHH", data[i : i + 5])
        result[token] = data[offset : offset + length]
        i += 5
    return result


def describe_prelogin(data):
    options = parse_prelogin(data)
    parts = []
    if 0x00 in options and len(options[0x00]) >= 4:
        v = options[0x00]
        parts.append("server %d.%d.%d" % (v[0], v[1], struct.unpack(">H", v[2:4])[0]))
    if 0x01 in options:
        e = options[0x01][0]
        parts.append("ENCRYPTION=%s (0x%02x)" % (ENCRYPTION_NAMES.get(e, "?"), e))
    return ", ".join(parts)


# ----------------------------------------------------------------------------
# LOGIN7


def encode_password(password):
    out = bytearray()
    for b in password.encode("utf-16-le"):
        out.append((((b & 0x0F) << 4) | ((b & 0xF0) >> 4)) ^ 0xA5)
    return bytes(out)


def login7_payload(tds_version):
    strings = [
        ("tdslite-probe", False),  # HostName
        (USER, False),  # UserName
        (PASSWORD, True),  # Password
        ("tds8_probe", False),  # AppName
        (HOST, False),  # ServerName
        ("", False),  # Unused / extension
        ("tdslite", False),  # CltIntName (library name)
        ("", False),  # Language
        ("master", False),  # Database
    ]
    fixed_size = 36
    # offset table: 9 strings, ClientID(6), SSPI, AtchDBFile, ChangePassword,
    # cbSSPILong
    table_size = 9 * 4 + 6 + 4 + 4 + 4 + 4
    offset = fixed_size + table_size
    table, data = b"", b""
    for text, is_password in strings:
        raw = encode_password(text) if is_password else text.encode("utf-16-le")
        table += struct.pack("<HH", offset + len(data), len(text))
        data += raw
    end = offset + len(data)
    table += b"\x00" * 6  # ClientID
    table += struct.pack("<HH", end, 0)  # SSPI
    table += struct.pack("<HH", end, 0)  # AtchDBFile
    table += struct.pack("<HH", end, 0)  # ChangePassword
    table += struct.pack("<I", 0)  # cbSSPILong
    fixed = struct.pack(
        "<IIIIIIBBBBiI",
        end,  # Length
        tds_version,
        4096,  # PacketSize
        0,  # ClientProgVer
        os.getpid(),  # ClientPID
        0,  # ConnectionID
        0xE0,  # OptionFlags1
        0x03,  # OptionFlags2
        0x00,  # TypeFlags
        0x00,  # OptionFlags3
        0,  # ClientTimeZone
        0x0409,  # ClientLCID
    )
    return fixed + table + data


def describe_login_response(data):
    """Walk the tokens of a login response; returns (success, description)."""
    i, notes, success = 0, [], False
    while i < len(data):
        token = data[i]
        if token in (0xAA, 0xAB, 0xAD, 0xE3, 0xAE):
            if token == 0xAE:  # FEATUREEXTACK: list of features, 0xFF ends
                return success, "; ".join(notes + ["FEATUREEXTACK"])
            (length,) = struct.unpack("<H", data[i + 1 : i + 3])
            body = data[i + 3 : i + 3 + length]
            if token == 0xAD:
                success = True
                (version,) = struct.unpack(">I", body[1:5])
                notes.append("LOGINACK tds=0x%08x" % version)
            elif token == 0xAA:
                number, _state, _cls = struct.unpack("<IBB", body[:6])
                (n,) = struct.unpack("<H", body[6:8])
                text = body[8 : 8 + 2 * n].decode("utf-16-le", "replace")
                notes.append("ERROR %d: %s" % (number, text))
            i += 3 + length
        elif token == 0xFD:  # DONE
            break
        else:
            notes.append("token 0x%02x (stopped parsing)" % token)
            break
    return success, "; ".join(notes) if notes else "empty response"


# ----------------------------------------------------------------------------
# Connections


def open_connection(strict, alpn, tls12_only=False):
    raw = socket.create_connection((HOST, PORT), timeout=TIMEOUT)
    if not strict:
        return raw, ""
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    if CA_FILE:
        ctx.load_verify_locations(CA_FILE)
    else:
        ctx.check_hostname = False
        ctx.verify_mode = ssl.CERT_NONE
    if tls12_only:
        # BearSSL (ESP8266, many Arduino TLS clients) only does TLS 1.2
        ctx.maximum_version = ssl.TLSVersion.TLSv1_2
    if alpn:
        ctx.set_alpn_protocols(["tds/8.0"])
    conn = ctx.wrap_socket(raw, server_hostname=HOST)
    info = "%s, %s, alpn=%s" % (conn.version(), conn.cipher()[0], conn.selected_alpn_protocol())
    return conn, info


def run_case(name, strict, alpn, prelogin_encryption, tds_version, tls12_only=False):
    steps = []
    try:
        conn, tls_info = open_connection(strict, alpn, tls12_only)
        if tls_info:
            steps.append("TLS ok (%s)" % tls_info)
        with conn:
            if prelogin_encryption is not None:
                conn.sendall(tds_packet(MSG_PRELOGIN, prelogin_payload(prelogin_encryption)))
                _, data = recv_message(conn)
                steps.append("PRELOGIN ok (%s)" % describe_prelogin(data))
            conn.sendall(tds_packet(MSG_LOGIN7, login7_payload(tds_version)))
            _, data = recv_message(conn)
            success, description = describe_login_response(data)
            steps.append(description)
    except Exception as e:  # report every failure the same way
        success = False
        steps.append("%s: %s" % (type(e).__name__, e))
    print("%-4s %-52s %s" % ("OK" if success else "FAIL", name, " -> ".join(steps)))
    sys.stdout.flush()
    return success


def main():
    print("### Server %s:%d" % (HOST, PORT))
    print()
    print("### Login cases")
    run_case("plaintext, no PRELOGIN, LOGIN7 7.1 (tdslite today)", False, False, None, TDS_71)
    run_case("plaintext, PRELOGIN NOT_SUP, LOGIN7 7.1", False, False, 2, TDS_71)

    for alpn in (True, False):
        for prelogin in (None, 0, 2):
            for version, vname in ((TDS_71, "7.1"), (TDS_74, "7.4"), (TDS_80, "8.0")):
                name = "strict, %s, %s, LOGIN7 %s" % (
                    "ALPN" if alpn else "no ALPN",
                    "no PRELOGIN"
                    if prelogin is None
                    else "PRELOGIN %s" % ENCRYPTION_NAMES[prelogin],
                    vname,
                )
                run_case(name, True, alpn, prelogin, version)

    # The ENCRYPTION values the server accepts inside TLS
    for enc in (1, 3, 8):
        run_case(
            "strict, ALPN, PRELOGIN %s, LOGIN7 7.4" % ENCRYPTION_NAMES[enc], True, True, enc, TDS_74
        )

    for alpn in (True, False):
        run_case(
            "strict, TLS 1.2, %s, no PRELOGIN, LOGIN7 7.1" % ("ALPN" if alpn else "no ALPN"),
            True, alpn, None, TDS_71, tls12_only=True,
        )

    print()
    print("### TLS details (openssl s_client)")
    target = "%s:%d" % (HOST, PORT)
    checks = [
        ("TLS 1.2", ["-tls1_2"]),
        ("TLS 1.3", ["-tls1_3"]),
    ]
    for name, args in checks:
        try:
            out = subprocess.run(
                ["openssl", "s_client", "-connect", target, "-alpn", "tds/8.0", "-brief"] + args,
                input=b"",
                capture_output=True,
                timeout=20,
            )
            text = (out.stdout + out.stderr).decode("utf-8", "replace")
        except Exception as e:
            text = "%s: %s" % (type(e).__name__, e)
        interesting = [
            line.strip()
            for line in text.splitlines()
            if any(
                k in line
                for k in (
                    "Protocol version",
                    "Ciphersuite",
                    "Peer certificate",
                    "Server Temp Key",
                    "Max Fragment",
                    "ALPN",
                    "Signature type",
                    "error",
                    "alert",
                )
            )
        ]
        print("--- %s" % name)
        for line in interesting or [text.strip()[:400]]:
            print("    " + line)

    # Max fragment length (RFC 6066): lets a board use a small TLS receive
    # buffer. Negotiated only if the server echoes the extension.
    for size in (512, 1024, 2048, 4096):
        try:
            out = subprocess.run(
                ["openssl", "s_client", "-connect", target, "-tls1_2", "-maxfraglen", str(size),
                 "-trace"],
                input=b"", capture_output=True, timeout=20,
            )
            text = (out.stdout + out.stderr).decode("utf-8", "replace")
            server_part = text[text.find("ServerHello"):] if "ServerHello" in text else ""
            server_part = server_part[: server_part.find("ServerHelloDone")]
            echoed = "max_fragment_length" in server_part
            print("--- max fragment length %d: %s" % (size, "accepted" if echoed else "NOT accepted"))
        except Exception as e:
            print("--- max fragment length %d: %s: %s" % (size, type(e).__name__, e))

    # Certificate key type and size
    try:
        pem = ssl.get_server_certificate((HOST, PORT), timeout=TIMEOUT)
        out = subprocess.run(
            ["openssl", "x509", "-noout", "-text"], input=pem.encode(), capture_output=True
        ).stdout.decode()
        keep = ("Public Key Algorithm", "Public-Key", "Signature Algorithm", "Subject:", "Not After")
        print("--- certificate")
        for line in out.splitlines():
            if any(k in line for k in keep):
                print("    " + line.strip())
    except Exception as e:
        print("--- certificate: %s: %s" % (type(e).__name__, e))


if __name__ == "__main__":
    main()
