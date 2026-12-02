#!/usr/bin/env python3
# ____________________________________________________
# Writes the seeds of the fuzz_request target: requests
# with each parameter type, in the input format that
# fuzz_request.cpp describes. Nothing in them comes from
# a server, so there is nothing to scrub.
#
# Usage: make_request_seeds.py <corpus dir>
#
# SPDX-License-Identifier:    MIT
# ____________________________________________________

import os
import struct
import sys

# The server's response: DONE, in one packet (TDS 7.1 row count)
DONE = bytes([0x04, 0x01, 0x00, 0x11, 0x00, 0x00, 0x01, 0x00,
              0xFD, 0x10, 0x00, 0xC1, 0x00, 0x01, 0x00, 0x00, 0x00])


def text(s, wide, length_format):
    data = s.encode("utf-16-le") if wide else s.encode("ascii")
    return struct.pack(length_format, len(s)) + data


def seed(command, params, options=0, options2=1, wide=False):
    out = bytes([options | (4 if wide else 0), options2])
    for s in ("fuzz", "tempdb", "sa", "fuzz", "fuzz-app"):
        out += text(s, wide, "<B")
    out += struct.pack("<H", 4096)
    out += text(command, wide, "<H")
    out += bytes([len(params)])
    for dtype, size, value in params:
        out += struct.pack("<BIH", dtype, size, len(value)) + value
    return out + DONE


# (type, type size, value)
PARAMS = {
    "bit": (0x32, 1, b"\x01"),
    "tinyint": (0x30, 1, b"\xC8"),
    "smallint": (0x34, 2, struct.pack("<h", -300)),
    "int": (0x38, 4, struct.pack("<i", -70000)),
    "bigint": (0x7F, 8, struct.pack("<q", -5000000000)),
    "real": (0x3B, 4, struct.pack("<f", 1.5)),
    "varchar": (0xA7, 10, b"abc"),
    "char": (0xAF, 5, b"abc"),
    "nvarchar": (0xE7, 20, "\u00e7\u20ac".encode("utf-16-le")),
    "nchar": (0xEF, 8, "ab".encode("utf-16-le")),
    "guid": (0x24, 16, bytes(range(16))),
    "binary": (0xAD, 4, b"\x0a\x0b"),
    "varbinary": (0xA5, 10, b"\x0a\x0b\xff"),
    "null_int": (0x38, 4, b""),
    "null_varchar": (0xA7, 10, b""),
}


def main():
    if len(sys.argv) != 2:
        sys.exit("usage: make_request_seeds.py <corpus dir>")
    out = os.path.join(sys.argv[1], "fuzz_request")
    os.makedirs(out, exist_ok=True)
    seeds = {f"rpc_{name}": seed("SELECT @p0", [p]) for name, p in PARAMS.items()}
    seeds["rpc_all"] = seed("SELECT 1", list(PARAMS.values())[:8])
    seeds["rpc_wide"] = seed("SELECT @p0", [PARAMS["int"], PARAMS["nvarchar"]], wide=True)
    seeds["rpc_strict"] = seed("SELECT @p0", [PARAMS["int"]], options=1)
    seeds["prepexec"] = seed("SELECT @p0", [PARAMS["int"]], options=1 << 3)
    seeds["query"] = seed("SELECT 1", [], options=2 << 3)
    seeds["query_wide"] = seed("SELECT N'\u00e7'", [], options=2 << 3, wide=True)
    for name, data in seeds.items():
        with open(os.path.join(out, name), "wb") as f:
            f.write(data)
    print(f"{len(seeds)} seeds in {out}")


if __name__ == "__main__":
    main()
