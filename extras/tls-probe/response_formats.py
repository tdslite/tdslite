#!/usr/bin/env python3
"""Which TDS format version does SQL Server 2025 use, per feature, on a strict
(TDS 8.0) connection with a 7.1 login? Compares the token streams of:

  plain71   plaintext, LOGIN7 7.1   (reference: what tdslite parses today)
  strict71  strict,    LOGIN7 7.1   (tdslite's strict mode)
  plain74   plaintext, LOGIN7 7.4   (what the newer formats look like)

Each response is decoded with a 7.1 and a 7.2+ token walker; the decoded
streams are then compared with plain71 (DONE row counts compared by value).

Finding (SQL Server 2025): apart from the framing (ALL_HEADERS, 8-byte DONE
row counts after the login), strict71 gets the 7.1 formats: (max) types as
text/ntext/image, xml as ntext, date and time types as nvarchar,
hierarchyid as varbinary, no NBCROW, 2-byte error line numbers, no
transaction ENVCHANGEs, and the 7.1 RETURNVALUE layout.

Usage: response_formats.py [host] [port]
  TDS_PASSWORD  sa password
  TDS_CA_FILE   CA certificate to verify the server with (optional)
"""
import struct

import tds8_probe as p  # noqa: E402

ALL_HEADERS = struct.pack("<IIHQI", 22, 18, 2, 0, 1)
COLLATION = bytes([0x09, 0x04, 0xD0, 0x00, 0x34])

# --------------------------------------------------------------------------
# Token walker


class Fmt:
    def __init__(self, name, usertype, done, modern):
        self.name, self.usertype, self.done, self.modern = name, usertype, done, modern


FMT_71 = Fmt("7.1", 2, 4, False)
FMT_71_DONE8 = Fmt("7.1+8-byte DONE", 2, 8, False)
FMT_72 = Fmt("7.2+", 4, 8, True)

FIXED = {0x1F: 0, 0x30: 1, 0x32: 1, 0x34: 2, 0x38: 4, 0x3A: 4, 0x3B: 4, 0x3C: 8, 0x3D: 8,
         0x3E: 8, 0x7A: 4, 0x7F: 8}
BYTELEN = {0x26, 0x68, 0x6D, 0x6E, 0x6F, 0x24}
DECN = {0x6A, 0x6C}
USHORT_CHARS = {0xA7, 0xAF, 0xE7, 0xEF}
USHORT_BIN = {0xA5, 0xAD}
NEW_73 = {0x28, 0x29, 0x2A, 0x2B}  # date, time, datetime2, datetimeoffset
TYPE_NAMES = {0x26: "intn", 0x38: "int", 0x32: "bit", 0x7F: "bigint", 0x6D: "floatn",
              0x6E: "moneyn", 0x6F: "datetimen", 0x24: "guid", 0x6A: "decimal",
              0x6C: "numeric", 0xA7: "varchar", 0xAF: "char", 0xE7: "nvarchar",
              0xEF: "nchar", 0xA5: "varbinary", 0xAD: "binary", 0x23: "text",
              0x63: "ntext", 0x22: "image", 0x62: "sql_variant", 0xF1: "xml",
              0xF0: "udt", 0x28: "date", 0x29: "time", 0x2A: "datetime2",
              0x2B: "datetimeoffset", 0x30: "tinyint", 0x34: "smallint", 0x3E: "float",
              0x3D: "datetime", 0x1F: "null"}


class Bad(Exception):
    pass


class Reader:
    def __init__(self, data):
        self.d, self.i = data, 0

    def take(self, n):
        if self.i + n > len(self.d):
            raise Bad("ran past the end at %d (+%d)" % (self.i, n))
        v = self.d[self.i:self.i + n]
        self.i += n
        return v

    def u8(self):
        return self.take(1)[0]

    def u16(self):
        return struct.unpack("<H", self.take(2))[0]

    def u32(self):
        return struct.unpack("<I", self.take(4))[0]

    def u64(self):
        return struct.unpack("<Q", self.take(8))[0]

    def bvarchar(self):
        return self.take(2 * self.u8()).decode("utf-16-le")

    def usvarchar(self):
        return self.take(2 * self.u16()).decode("utf-16-le")


def read_typeinfo(r, fmt):
    t = r.u8()
    ti = {"type": t, "name": TYPE_NAMES.get(t, "0x%02x" % t)}
    if t in FIXED:
        ti["kind"] = "fixed"
    elif t in BYTELEN:
        ti["kind"], ti["max"] = "byte", r.u8()
    elif t in DECN:
        ti["kind"], ti["max"], ti["prec"], ti["scale"] = "byte", r.u8(), r.u8(), r.u8()
    elif t in NEW_73:
        if not fmt.modern:
            raise Bad("type %s does not exist in 7.1" % ti["name"])
        ti["kind"] = "byte"
        if t != 0x28:
            ti["scale"] = r.u8()
    elif t in USHORT_CHARS or t in USHORT_BIN:
        ti["max"] = r.u16()
        if t in USHORT_CHARS:
            ti["collation"] = r.take(5)
        ti["kind"] = "plp" if (fmt.modern and ti["max"] == 0xFFFF) else "ushort"
    elif t in (0x23, 0x63, 0x22):
        ti["kind"], ti["max"] = "text", r.u32()
        if t != 0x22:
            ti["collation"] = r.take(5)
    elif t == 0x62:
        ti["kind"], ti["max"] = "long", r.u32()
    elif t == 0xF1:
        if not fmt.modern:
            raise Bad("xml does not exist in 7.1")
        if r.u8():
            ti["schema"] = (r.bvarchar(), r.bvarchar(), r.usvarchar())
        ti["kind"] = "plp"
    elif t == 0xF0:
        if not fmt.modern:
            raise Bad("udt does not exist in 7.1")
        ti["max"] = r.u16()
        ti["udt"] = (r.bvarchar(), r.bvarchar(), r.bvarchar(), r.usvarchar())
        ti["kind"] = "plp"
    else:
        raise Bad("unknown type 0x%02x" % t)
    return ti


def read_value(r, ti):
    k = ti["kind"]
    if k == "fixed":
        return r.take(FIXED[ti["type"]])
    if k == "byte":
        n = r.u8()
        return None if n == 0 else r.take(n)
    if k == "ushort":
        n = r.u16()
        return None if n == 0xFFFF else r.take(n)
    if k == "long":
        n = r.u32()
        return None if n == 0 else r.take(n)
    if k == "text":
        n = r.u8()
        if n == 0:
            return None
        r.take(n + 8)  # text pointer + timestamp
        return r.take(r.u32())
    if k == "plp":
        total = r.u64()
        if total == 0xFFFFFFFFFFFFFFFF:
            return None
        out = b""
        while True:
            n = r.u32()
            if n == 0:
                return out
            out += r.take(n)
    raise Bad("kind " + k)


def walk(data, fmt):
    """Decode a response; returns (tokens, notes). Raises Bad if it doesn't fit."""
    r, toks, cols = Reader(data), [], None
    notes = {"envchange": [], "error_line_bytes": set(), "types": [], "tokens": set()}
    while r.i < len(r.d):
        tok = r.u8()
        notes["tokens"].add("0x%02x" % tok)
        if tok == 0x81:  # COLMETADATA
            n = r.u16()
            cols = []
            if n != 0xFFFF:
                for _ in range(n):
                    ut = r.take(fmt.usertype)
                    flags = r.u16()
                    ti = read_typeinfo(r, fmt)
                    if ti["kind"] == "text":
                        if fmt.modern:
                            tname = [r.usvarchar() for _ in range(r.u8())]
                        else:
                            tname = [r.usvarchar()]
                        ti["table"] = tname
                    name = r.bvarchar()
                    cols.append(ti)
                    notes["types"].append("%s:%s" % (name, ti["name"] + (
                        "(max)" if ti.get("max") == 0xFFFF else "")))
                    toks.append(("col", name, ti["name"], ti.get("max"), ut, flags))
        elif tok == 0xD1:  # ROW
            toks.append(("row", tuple(read_value(r, c) for c in cols)))
        elif tok == 0xD2:  # NBCROW (7.4)
            if not fmt.modern:
                raise Bad("NBCROW does not exist in 7.1")
            bitmap = r.take((len(cols) + 7) // 8)
            vals = []
            for i, c in enumerate(cols):
                vals.append(None if bitmap[i // 8] & (1 << (i % 8)) else read_value(r, c))
            toks.append(("row", tuple(vals)))
        elif tok in (0xFD, 0xFE, 0xFF):  # DONE, DONEPROC, DONEINPROC
            status, cur = r.u16(), r.u16()
            rows = r.take(fmt.done)
            toks.append(("done", tok, status, cur, int.from_bytes(rows, "little")))
        elif tok in (0xAA, 0xAB):  # ERROR, INFO
            body = Reader(r.take(r.u16()))
            number, state, cls = body.u32(), body.u8(), body.u8()
            msg, srv, proc = body.usvarchar(), body.bvarchar(), body.bvarchar()
            rest = body.d[body.i:]
            notes["error_line_bytes"].add(len(rest))
            toks.append(("msg", tok, number, state, cls, msg, proc,
                         int.from_bytes(rest, "little")))
        elif tok == 0xE3:  # ENVCHANGE
            body = r.take(r.u16())
            notes["envchange"].append(body[0])
            # values like the transaction descriptor differ per connection
            toks.append(("env", body[0]))
        elif tok == 0x79:  # RETURNSTATUS
            toks.append(("status", r.u32()))
        elif tok == 0xAC:  # RETURNVALUE
            ordinal, name, st = r.u16(), r.bvarchar(), r.u8()
            ut, flags = r.take(fmt.usertype), r.u16()
            ti = read_typeinfo(r, fmt)
            toks.append(("retval", ordinal, name, st, ti["name"], read_value(r, ti)))
        elif tok == 0xAD:  # LOGINACK
            body = r.take(r.u16())
            toks.append(("loginack", body[1:5].hex()))
        elif tok in (0xA9, 0xA4, 0xA5):  # ORDER, TABNAME, COLINFO
            toks.append(("lenprefixed", tok, r.take(r.u16())))
        elif tok == 0xAE:  # FEATUREEXTACK
            feats = []
            while True:
                fid = r.u8()
                if fid == 0xFF:
                    break
                feats.append(fid)
                r.take(r.u32())
            toks.append(("featureextack", tuple(feats)))
        elif tok == 0xE4:  # SESSIONSTATE
            r.take(r.u32())
            toks.append(("sessionstate",))
        else:
            raise Bad("unknown token 0x%02x at %d" % (tok, r.i - 1))
    return toks, notes


def decode(data):
    """The formats a response decodes with, and the result with the first one."""
    fits, first = [], None
    for fmt in (FMT_71, FMT_71_DONE8, FMT_72):
        try:
            res = walk(data, fmt)
            fits.append(fmt.name)
            if first is None:
                first = res
        except (Bad, UnicodeDecodeError, IndexError, struct.error):
            pass
    return fits, first


# --------------------------------------------------------------------------
# Requests


def sql_batch(sql, headers):
    return p.tds_packet(0x01, (ALL_HEADERS if headers else b"") + sql.encode("utf-16-le"))


def bvarchar(s):
    return bytes([len(s)]) + s.encode("utf-16-le")


def nvarchar_param(value, name=""):
    raw = value.encode("utf-16-le")
    return (bvarchar(name) + b"\x00" + b"\xe7" + struct.pack("<H", 8000) + COLLATION +
            struct.pack("<H", len(raw)) + raw)


def int_out_param(name):
    return bvarchar(name) + b"\x01" + b"\x26\x04" + b"\x04" + struct.pack("<i", 0)


def rpc_with_output(headers):
    payload = (ALL_HEADERS if headers else b"") + struct.pack("<HHH", 0xFFFF, 10, 0)
    payload += nvarchar_param("SET @o = 42; SELECT 7 AS seven")
    payload += nvarchar_param("@o int OUTPUT")
    payload += int_out_param("@o")
    return p.tds_packet(0x03, payload)


NULLS = ", ".join("CAST(NULL AS int) AS n%d" % i for i in range(20))

CASES = [
    ("data types (7.2-7.4 changes)",
     "SELECT CAST(1 AS int) AS i, CAST(1 AS bigint) AS bi, CAST(1 AS bit) AS b,"
     " CAST(1.5 AS float) AS f, CAST(1.5 AS money) AS m, CAST(1.25 AS decimal(10,2)) AS dec,"
     " CAST('a' AS varchar(10)) AS v, CAST(N'a' AS nvarchar(10)) AS nv,"
     " CAST('abc' AS varchar(max)) AS vmax, CAST(N'abc' AS nvarchar(max)) AS nvmax,"
     " CAST(0x0102 AS varbinary(max)) AS vbmax, CAST('<a>1</a>' AS xml) AS x,"
     " CAST('2024-01-02 03:04:05.1234567' AS datetime2) AS dt2,"
     " CAST('2024-01-02' AS date) AS d, CAST('03:04:05.12' AS time) AS t,"
     " CAST('2024-01-02 03:04:05 +02:00' AS datetimeoffset) AS dto,"
     " CAST('2024-01-02 03:04:05' AS datetime) AS dt,"
     " CAST('6F9619FF-8B86-D011-B42D-00C04FC964FF' AS uniqueidentifier) AS g,"
     " CAST(5 AS sql_variant) AS sv, CAST('/1/2/' AS hierarchyid) AS h"),
    ("text / ntext / image (7.2 changed the table name)",
     "SET NOCOUNT ON; CREATE TABLE #lob (a text, b ntext, c image);"
     " INSERT INTO #lob VALUES ('hello', N'world', 0x0102);"
     " SELECT a, b, c FROM #lob; DROP TABLE #lob"),
    ("row of NULLs (7.4: NBCROW)", "SELECT " + NULLS),
    ("errors (7.2: 4-byte line number)",
     "SELECT 1\nSELECT 2\nRAISERROR('raised on line 3', 16, 1)\nPRINT 'info on line 4'"),
    ("error in a procedure",
     "EXEC sp_executesql N'SELECT 1/0'"),
    ("transactions (7.2: ENVCHANGE 8/9/10)",
     "BEGIN TRAN; SELECT 1 AS a; COMMIT; BEGIN TRAN; SELECT 2 AS b; ROLLBACK"),
    ("database / language change",
     "USE tempdb; USE master; SET LANGUAGE us_english"),
]


def connect(strict, version):
    conn, _ = p.open_connection(strict, True)
    conn.sendall(p.tds_packet(p.MSG_LOGIN7, p.login7_payload(version)))
    _, data = p.recv_message(conn)
    return conn, data


MODES = [("plain71", False, 0x71000001, False), ("strict71", True, 0x71000001, True),
         ("plain74", False, 0x74000004, True)]


def describe(fits, res):
    if not res:
        return "decodes with no format"
    toks, notes = res
    extra = []
    if notes["envchange"]:
        extra.append("envchange types %s" % sorted(set(notes["envchange"])))
    if notes["error_line_bytes"]:
        extra.append("error line number %s bytes" % sorted(notes["error_line_bytes"]))
    return "decodes as [%s]%s" % (", ".join(fits), "; " + "; ".join(extra) if extra else "")


def main():
    conns, results = {}, {}
    for name, strict, version, _ in MODES:
        conns[name], login = connect(strict, version)
        results[("login", name)] = login

    def run(label, make_request):
        for name, _, _, headers in MODES:
            conns[name].sendall(make_request(headers))
            _, data = p.recv_message(conns[name])
            results[(label, name)] = data

    for label, sql in CASES:
        run(label, lambda h, sql=sql: sql_batch(sql, h))
    run("RPC output parameter (7.2: RETURNVALUE layout)", rpc_with_output)

    labels = ["login"] + [c[0] for c in CASES] + ["RPC output parameter (7.2: RETURNVALUE layout)"]
    for label in labels:
        print("### " + label)
        ref = None
        for name, _, _, _ in MODES:
            data = results[(label, name)]
            fits, res = decode(data)
            line = "  %-9s %s" % (name, describe(fits, res))
            if name == "plain71":
                ref = res
            elif res and ref:
                if label == "login":
                    same = [t for t in res[0] if t[0] != "loginack"] == \
                           [t for t in ref[0] if t[0] != "loginack"]
                else:
                    same = res[0] == ref[0]
                line += "  | %s plain71" % ("SAME tokens as" if same else "DIFFERS from")
                if not same and name == "strict71":
                    a, b = ref[0], res[0]
                    for i in range(max(len(a), len(b))):
                        x = a[i] if i < len(a) else None
                        y = b[i] if i < len(b) else None
                        if x != y:
                            line += "\n      first difference at token %d:\n        plain71:  %r\n        strict71: %r" % (i, x, y)
                            break
            print(line)
            if label == CASES[0][0] and res and name != "plain71":
                print("      columns: " + " ".join(res[1]["types"]))
        print()

    # MARS: PRELOGIN inside TLS, asking for MARS
    print("### MARS (PRELOGIN with MARS=1 after the TLS handshake)")
    conn, _ = p.open_connection(True, True)
    with conn:
        version = struct.pack(">IH", 0x00080002, 0)
        opts = [(0x00, version), (0x01, b"\x02"), (0x04, b"\x01")]
        size = 5 * len(opts) + 1
        table, body = b"", b""
        for tok, val in opts:
            table += struct.pack(">BHH", tok, size + len(body), len(val))
            body += val
        conn.sendall(p.tds_packet(p.MSG_PRELOGIN, table + b"\xff" + body))
        _, data = p.recv_message(conn)
        opts = p.parse_prelogin(data)
        print("  server PRELOGIN answer: MARS=%s ENCRYPTION=%s" % (
            opts.get(0x04, b"?").hex(), opts.get(0x01, b"?").hex()))
    for c in conns.values():
        c.close()


if __name__ == "__main__":
    main()
