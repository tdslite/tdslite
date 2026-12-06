# Requirements: packets

Extracted from [MS-TDS] rev 33.0 (`extras/docs/ms-tds-r33.0.pdf`), sections 1.7, 1.9, 2.2.3, 2.2.5.1
(general rules) and the section 6 notes that bear on them. Line numbers refer to the pdftotext
extraction (`ms-tds.txt`). Each entry ends with a `Disposition` line, checked by `tools/coverage.py`:

- `test`: one or more tests cite this ID in `TDS_SPEC` (deviations included).
- `n/a: <reason>`: does not bind tdslite as a TDS 7.1 client (not in 7.1, server-only,
  optional feature tdslite does not implement, informative).
- `untestable: <reason>`: binds the client but cannot be observed through the harness.

Tests: `c01_packets.cpp`. Neighbouring sections are owned by other areas: 2.1 transport (requests,
TRN-*), 2.2 and 2.2.1 message overview (sequencing, MSG-*), 2.2.1.7 attention (sequencing, ATN-*),
2.2.4 token classes (tokens, TOK-*/GEN-*).

Besides the per-test checks, the fake server checks the header of every client packet in every test
(type, Length = bytes written, Length <= negotiated size, defined status bits, Window = 0, SPID, PacketID
increment, no type change within a message).

## Reference

## Cross-reference pointers outside this area (reference)

These are 7.1-relevant version annotations found by grep beyond line 3100. I did not catalog them here.
- line 3305-3330: LOGIN7 OptionFlags. fLanguage and fODBC carry "(removed in TDS 7.2)" tags and fSQLType/fChangePassword/fUserInstance "(introduced in TDS 7.2)" tags. The column alignment there is suspect, so verify it.
- line 3351-3382: LOGIN7 offsets. ibHostName "(introduced in TDS 7.4)" is likely misaligned. cbSSPI/ibAtchDBFile/cchAtchDBFile are 7.2. In 7.1, cbSSPI etc. may be absent: check the fixed LOGIN7 header length for 7.1.
- line 3466: "0x00000071 for TDS 7.1" (TDSVersion example).
- line 3529, 3562: TEXTSIZE default 0x7FFFFFFF for TDS 7.2 and earlier.
- line 4385: "For TDS versions earlier than TDS 7.2, the server SHOULD send the SSL handshake payloads as data in a table response message (0x04)". This is critical for TLS in 7.1.
- line 4515-4516: RPC BatchFlag "%x80 / %xFF (changed to %xFF in TDS 7.2)", so 7.1 uses 0x80 between RPCs. NoExecFlag 0xFE is 7.2.
- line 4798: TM request types 5-9 are 7.2.
- line 4990, 5259, 7000: UserType = USHORT in 7.1 (changed to ULONG in 7.2) in ALTMETADATA, COLMETADATA and RETURNVALUE.
- line 5000-5022, 5265-5312: COLMETADATA flags fIdentity/fComputed/etc. are 7.2+ (so reserved in 7.1). TableName for text columns is a single US_VARCHAR in 7.1.
- line 5655, 5721, 5797: DoneRowCount LONG in 7.1.
- line 5918: ENVCHANGE types 8-19 are 7.2 or later. In 7.1 only types 1-7 apply.
- line 6105, 6648: ERROR/INFO LineNumber = USHORT in 7.1 (LONG in 7.2).
- line 6863-6872: OFFSET token removed in 7.2.
- line 7352-7356: TABNAME layout changed in "TDS 7.1 Revision 1". The comment column is garbled, so verify it carefully. This matters because 0x71000001 IS 7.1 Revision 1.

## Byte layouts for TDS 7.1 (reference)

#### Packet header (2.2.3.1), 8 bytes

| Offset | Width | Field    | Endianness | Values |
|-------:|------:|----------|------------|--------|
| 0 | 1 | Type     | n/a        | see the type table |
| 1 | 1 | Status   | bit field  | see the status table |
| 2 | 2 | Length   | BIG-endian | total packet length including the 8-byte header. Negotiated packet size in [512, 32767], default 4096 |
| 4 | 2 | SPID     | BIG-endian | the client sends 0x0000 (SHOULD) or the SPID. Server: its session id |
| 6 | 1 | PacketID | n/a        | +1 per packet modulo 256. Starts at 0 or 1. Ignored by receivers |
| 7 | 1 | Window   | n/a        | SHOULD be 0x00, SHOULD be ignored |

Type values (2.2.3.1.1):

| Value | Hex  | Meaning | Data? | 7.1 client |
|------:|------|---------|-------|-----------|
| 1  | 0x01 | SQL batch | yes | emit |
| 2  | 0x02 | Pre-TDS7 login | yes | never (pre-7.0 only) |
| 3  | 0x03 | RPC | yes | emit |
| 4  | 0x04 | Tabular result (all server responses, incl. PRELOGIN response) | yes | parse |
| 5  | 0x05 | unused | | |
| 6  | 0x06 | Attention | no (header only, Length=8) | emit |
| 7  | 0x07 | Bulk load data | yes | emit (optional) |
| 8  | 0x08 | Federated auth token | yes | not-7.1 |
| 9-13 | 0x09-0x0D | unused | | |
| 14 | 0x0E | Transaction manager request | yes | emit (optional) |
| 15 | 0x0F | unused | | |
| 16 | 0x10 | TDS7 Login (LOGIN7) | yes | emit |
| 17 | 0x11 | SSPI | yes | emit (integrated auth) |
| 18 | 0x12 | Pre-Login | yes | emit |

Status bits (2.2.3.1.2). GARBLED in the extraction: the value column is shifted one row against the
descriptions (lines 1333-1353 show "0x00 / 0x01 "Normal" / 0x02 / 0x08 End of message ..."). Reconstructed
from the order of the descriptions (Normal, EOM, Ignore, RESETCONNECTION, RESETCONNECTIONSKIPTRAN) and from
the explicit in-text references in 2.2.1.7 ("EOM bit (0x01)", "ignore bit (0x02)"):

| Value | Name | Direction | Version |
|------:|------|-----------|---------|
| 0x00 | Normal message (not the last packet) | both | all |
| 0x01 | EOM: last packet of the message | both | all |
| 0x02 | IGNORE: ignore this event, 0x01 MUST also be set | client to server | all |
| 0x08 | RESETCONNECTION: first packet only. Batch/RPC/TM only. Not with 0x10 | client to server | introduced in 7.1 |
| 0x10 | RESETCONNECTIONSKIPTRAN | client to server | 7.3+, not 7.1 |
| others (0x04, 0x20, 0x40, 0x80) | not used, MUST be ignored | | |

Maximum payload per packet = negotiated size - 8. In 7.1 non-final client packets need not be full
(the "MUST be full" rule is 7.3+).

#### Token classes (2.2.4.2.1). Bit 0 = MSB.

| Pattern (bits 2-3) | Class | Following data |
|---|---|---|
| xx01xxxx | zero-length | none (but ROW 0xD1 and ALTROW 0xD3 are in this class and carry metadata-driven data) |
| xx11xxxx | fixed-length | bits 4-5: 00 gives 1 byte, 01 gives 2, 10 gives 4, 11 gives 8 |
| xx10xxxx | variable-length | length prefix. USHORT for all 7.1 tokens of this class (width not stated in this range) |
| xx00xxxx | variable-count | USHORT count (COLMETADATA 0x81, ALTMETADATA 0x88) |

Checks: 0xFD/0xFE/0xFF = 1111 11xx, which is fixed with 8 bytes. That matches the 7.1 DONE size of 8 (in 7.2+ DONE is 12 bytes and breaks the class rule).
0x79 = 0111 1001, fixed with 4 bytes (RETURNSTATUS LONG). 0x78 = 0111 1000, fixed with 4 bytes (OFFSET).

#### Token values (2.2.5.8). GARBLED in the extraction, reconstructed.

The names list (24 entries) and the hex value list (24 entries) appear as separate column runs.
Pairing them by order gives the table below. It matches all the "The token value is 0x.." statements
found in 2.2.7.x (for example TABNAME 0xA4 at line 7347, NBCROW 0xD2 at line 6786). The "(introduced in ...)"
comments are also shifted. They belong to DATACLASSIFICATION, FEATUREEXTACK, FEDAUTHINFO (7.4), NBCROW (7.3)
and SESSIONSTATE (7.4).

| Token | Hex | Class | 7.1? |
|---|---|---|---|
| TVP_ROW | 0x01 | (inside TVP only) | no (7.3) |
| OFFSET | 0x78 | fixed 4 | YES (removed in 7.2) |
| RETURNSTATUS | 0x79 | fixed 4 | yes |
| COLMETADATA | 0x81 | var-count | yes |
| ALTMETADATA | 0x88 | var-count | yes (COMPUTE) |
| DATACLASSIFICATION | 0xA3 | special | no (7.4) |
| TABNAME | 0xA4 | USHORT len | yes (layout changed in 7.1 Rev 1) |
| COLINFO | 0xA5 | USHORT len | yes |
| ORDER | 0xA9 | USHORT len | yes |
| ERROR | 0xAA | USHORT len | yes |
| INFO | 0xAB | USHORT len | yes |
| RETURNVALUE | 0xAC | USHORT len (spec) / metadata-walked | yes |
| LOGINACK | 0xAD | USHORT len | yes |
| FEATUREEXTACK | 0xAE | special | no (7.4) |
| ROW | 0xD1 | metadata-driven | yes |
| NBCROW | 0xD2 | metadata-driven | no (7.3) |
| ALTROW | 0xD3 | metadata-driven | yes (COMPUTE) |
| ENVCHANGE | 0xE3 | USHORT len | yes |
| SESSIONSTATE | 0xE4 | DWORD len | no (7.4) |
| SSPI | 0xED | USHORT len | yes |
| FEDAUTHINFO | 0xEE | DWORD len | no (7.4) |
| DONE | 0xFD | fixed 8 (7.1) | yes |
| DONEPROC | 0xFE | fixed 8 (7.1) | yes |
| DONEINPROC | 0xFF | fixed 8 (7.1) | yes |

DONE/DONEPROC/DONEINPROC body in 7.1: `Status:USHORT LE | CurCmd:USHORT LE | DoneRowCount:LONG LE` = 8 bytes (APX-002).

#### Data type tokens

Fixed-length (2.2.5.4.2). No TYPE_VARLEN in TYPE_INFO. Real servers send ROW values with no length prefix (see DT-004 ambiguity):

| Type | Hex | SQL type | Data bytes | 7.1? |
|---|---|---|---|---|
| NULLTYPE | 0x1F | null | 0 | yes (server never emits it) |
| INT1TYPE | 0x30 | tinyint | 1 | yes |
| BITTYPE | 0x32 | bit | 1 | yes |
| INT2TYPE | 0x34 | smallint | 2 | yes |
| INT4TYPE | 0x38 | int | 4 | yes |
| DATETIM4TYPE | 0x3A | smalldatetime | 4 | yes |
| FLT4TYPE | 0x3B | real | 4 | yes |
| MONEYTYPE | 0x3C | money | 8 | yes |
| DATETIMETYPE | 0x3D | datetime | 8 | yes |
| FLT8TYPE | 0x3E | float | 8 | yes |
| MONEY4TYPE | 0x7A | smallmoney | 4 | yes |
| INT8TYPE | 0x7F | bigint | 8 | yes |

Variable-length (2.2.5.4.3). GARBLED in the extraction, reconstructed. The names, hex values and comments
appear as three separate runs. Pairing by order is consistent with every comment (for example 0x24 "UniqueIdentifier",
0x6A "Decimal", 0xA5 "VarBinary", 0xE7 "NVarChar", 0x62 "sql_variant") and with the BYTELEN/USHORTLEN/LONGLEN
group lists.

| Type | Hex | Length class | TYPE_INFO in 7.1 (after the type byte) | Valid value lengths | NULL encoding | 7.1? |
|---|---|---|---|---|---|---|
| GUIDTYPE | 0x24 | BYTELEN | maxlen BYTE (0x10) | 0x10 | len 0x00 | yes |
| INTNTYPE | 0x26 | BYTELEN | maxlen BYTE (1/2/4/8) | 1,2,4,8 | 0x00 | yes |
| DECIMALTYPE (legacy) | 0x37 | BYTELEN | maxlen BYTE, PRECISION, SCALE | 5,9,13,17 | 0x00 | parse-tolerate |
| NUMERICTYPE (legacy) | 0x3F | BYTELEN | maxlen BYTE, PRECISION, SCALE | 5,9,13,17 | 0x00 | parse-tolerate |
| BITNTYPE | 0x68 | BYTELEN | maxlen BYTE (0x01) | 1 | 0x00 | yes |
| DECIMALNTYPE | 0x6A | BYTELEN | maxlen BYTE, PRECISION, SCALE | 5,9,13,17 | 0x00 | yes |
| NUMERICNTYPE | 0x6C | BYTELEN | maxlen BYTE, PRECISION, SCALE | 5,9,13,17 | 0x00 | yes |
| FLTNTYPE | 0x6D | BYTELEN | maxlen BYTE (4/8) | 4,8 | 0x00 | yes |
| MONEYNTYPE | 0x6E | BYTELEN | maxlen BYTE (4/8) | 4,8 | 0x00 | yes |
| DATETIMNTYPE | 0x6F | BYTELEN | maxlen BYTE (4/8) | 4,8 | 0x00 | yes |
| DATENTYPE | 0x28 | (none) | none | 3 | 0x00 | no (7.3) |
| TIMENTYPE | 0x29 | (none) | SCALE | 3-5 | 0x00 | no (7.3) |
| DATETIME2NTYPE | 0x2A | (none) | SCALE | 6-8 | 0x00 | no (7.3) |
| DATETIMEOFFSETNTYPE | 0x2B | (none) | SCALE | 8-10 | 0x00 | no (7.3) |
| CHARTYPE (legacy) | 0x2F | BYTELEN | maxlen BYTE (no collation) | 0-255 | 0x00 | parse-tolerate |
| VARCHARTYPE (legacy) | 0x27 | BYTELEN | maxlen BYTE (no collation) | 0-255 | 0x00 | parse-tolerate |
| BINARYTYPE (legacy) | 0x2D | BYTELEN | maxlen BYTE | 0-255 | 0x00 | parse-tolerate |
| VARBINARYTYPE (legacy) | 0x25 | BYTELEN | maxlen BYTE | 0-255 | 0x00 | parse-tolerate |
| BIGVARBINARYTYPE | 0xA5 | USHORTLEN | maxlen USHORT (1-8000) | 0-8000 | 0xFFFF | yes |
| BIGVARCHARTYPE | 0xA7 | USHORTLEN | maxlen USHORT (1-8000), COLLATION(5) | 0-8000 | 0xFFFF | yes |
| BIGBINARYTYPE | 0xAD | USHORTLEN | maxlen USHORT (1-8000) | 0-8000 | 0xFFFF | yes |
| BIGCHARTYPE | 0xAF | USHORTLEN | maxlen USHORT (1-8000), COLLATION(5) | 0-8000 | 0xFFFF | yes |
| NVARCHARTYPE | 0xE7 | USHORTLEN | maxlen USHORT in bytes (2-8000, i.e. 1-4000 chars), COLLATION(5) | 0-8000 bytes, even | 0xFFFF | yes |
| NCHARTYPE | 0xEF | USHORTLEN | maxlen USHORT in bytes, COLLATION(5) | 0-8000 bytes | 0xFFFF | yes |
| XMLTYPE | 0xF1 | PLP | XML_INFO | PLP | PLP_NULL | no (7.2) |
| UDTTYPE | 0xF0 | PLP | UDT_INFO | PLP | PLP_NULL | no (7.2) |
| TEXTTYPE | 0x23 | LONGLEN | maxlen LONG, COLLATION(5), then (COLMETADATA only) TableName US_VARCHAR | 0-0x7FFFFFFF | see TEXT layout | yes |
| IMAGETYPE | 0x22 | LONGLEN | maxlen LONG, then (COLMETADATA only) TableName US_VARCHAR | 0-0x7FFFFFFF | see TEXT layout | yes |
| NTEXTTYPE | 0x63 | LONGLEN | maxlen LONG, COLLATION(5), then (COLMETADATA only) TableName US_VARCHAR | 0-0x7FFFFFFF | see TEXT layout | yes |
| SSVARIANTTYPE | 0x62 | LONGLEN | maxlen LONG (8009) | 0-8009 | LONGLEN 0 | spec says 7.2; SQL 2000 has it (DT-007) |
| TVPTYPE | 0xF3 | n/a | n/a | n/a | n/a | no (7.3) |

Max types (varchar(max) etc., USHORT maxlen 0xFFFF and then PLP) do not exist in 7.1.

#### Collation (2.2.5.1.2), 5 bytes

GARBLED in the extraction: the grammar names and right-hand sides are misaligned (lines 1739-1755). Reconstructed from
the field list "LCID(20) ColFlags(8) Version(4) SortId(8)" = 40 bits = 5 bytes, the LSB-first rule (2.2.5.1.1),
and the order "ColFlags = fIgnoreCase fIgnoreAccent fIgnoreKana fIgnoreWidth fBinary fBinary2 fUTF8 FRESERVEDBIT"
(the order in the garbled block; it agrees with common implementations).

Wire view as a little-endian 32-bit word (bytes 0-3) plus 1 byte:

| Bits of LE DWORD (bytes 0-3) | Field |
|---|---|
| 0-19 | LCID (20 bits). Byte 0 = LCID low 8, byte 1 = LCID bits 8-15, byte 2 low nibble = LCID bits 16-19 |
| 20 | fIgnoreCase (byte 2 & 0x10) |
| 21 | fIgnoreAccent (byte 2 & 0x20) |
| 22 | fIgnoreKana (byte 2 & 0x40) |
| 23 | fIgnoreWidth (byte 2 & 0x80) |
| 24 | fBinary (byte 3 & 0x01) |
| 25 | fBinary2 (byte 3 & 0x02) |
| 26 | fUTF8 (byte 3 & 0x04). Not used in 7.1 |
| 27 | reserved (byte 3 & 0x08) |
| 28-31 | Version (byte 3 high nibble). 0 = SQL 2000 collations |
| byte 4 | SortId. Non-zero = SQL collation (code page from SortId); 0 = Windows collation (code page from LCID) |

An all-zero value means a request for raw collation.
Example: SQL_Latin1_General_CP1_CI_AS = `09 04 D0 00 34`.

#### TYPE_INFO per class in 7.1 (2.2.5.6)

- Fixed: `TYPE` (1 byte).
- BYTELEN nullable (0x24, 0x26, 0x68, 0x6D, 0x6E, 0x6F) and legacy char/binary (0x2F, 0x27, 0x2D, 0x25): `TYPE MAXLEN:BYTE`.
- Decimal/numeric (0x6A, 0x6C, 0x37, 0x3F): `TYPE MAXLEN:BYTE PRECISION:BYTE SCALE:BYTE`. Precision 1-38, scale <= precision.
- USHORTLEN binary (0xA5, 0xAD): `TYPE MAXLEN:USHORT LE`.
- USHORTLEN char (0xA7, 0xAF, 0xE7, 0xEF): `TYPE MAXLEN:USHORT LE COLLATION:5`.
- LONGLEN text (0x23, 0x63): `TYPE MAXLEN:LONG LE COLLATION:5`. In COLMETADATA this is followed by TableName (US_VARCHAR in 7.1; outside this range).
- LONGLEN image (0x22): `TYPE MAXLEN:LONG LE`. In COLMETADATA this is followed by TableName.
- sql_variant (0x62): `TYPE MAXLEN:LONG LE` (8009).
- Not in 7.1: SCALE-only form (time types), bare VARLENTYPE (date), PARTLENTYPE with USHORTMAXLEN 0xFFFF, XML_INFO, UDT_INFO.

#### Value encodings (all little-endian unless stated)

- bit: 1 byte (0/1). tinyint: 1 byte unsigned. smallint: int16. int: int32. bigint: int64.
- real (FLT4 / FLTN len 4): IEEE-754 binary32 LE. float (FLT8 / FLTN len 8): IEEE-754 binary64 LE.
- smallmoney (MONEY4 / MONEYN len 4): int32 = value x 10^4 (extraction shows "104").
- money (MONEY / MONEYN len 8): int64 = value x 10^4, sent as two 4-byte LE halves, MORE significant half first:
  `hi:int32-LE | lo:uint32-LE`. Value = (hi << 32) | lo.
- smalldatetime (DATETIM4 / DATETIMN len 4): `days:USHORT` since 1900-01-01, then `minutes:USHORT` since midnight.
- datetime (DATETIME / DATETIMN len 8): `days:LONG` (signed) since 1900-01-01 (negative down to 1753-01-01),
  then `ticks:ULONG` in 1/300 s since midnight.
- decimal/numeric: `sign:BYTE` (0 = negative, 1 = non-negative), then a magnitude integer of 4, 8, 12 or 16 bytes LE
  (the value is unscaled x 10^s; extraction shows "10s"). Max width by precision: p 1-9 gives 4, 10-19 gives 8, 20-28 gives 12,
  29-38 gives 16. The actual width may be smaller than the max for the precision, but MUST be one of 4/8/12/16. So the
  BYTELEN value length is 5/9/13/17.
- uniqueidentifier: 16 bytes, "no specific interpretation" (in practice the Windows GUID layout: Data1 LE32, Data2 LE16,
  Data3 LE16, Data4[8]).
- timestamp/rowversion: 8 opaque bytes (as BIGBINARY(8)).
- char/varchar/text: bytes in the column collation's code page. nchar/nvarchar/ntext: UTF-16LE (UCS-2).
- sql_variant (LONGLEN-prefixed): `BASETYPE:BYTE PROPBYTES:BYTE PROPERTIES[PROPBYTES] DATAVAL[...]`.
  Properties by base type (table garbled, reconstructed): fixed types and GUID give 0 props. BIGVARBINARY/BIGBINARY give 2 (maxlen USHORT).
  NUMERICN/DECIMALN give 2 (precision, scale). BIGVARCHAR/BIGCHAR/NVARCHAR/NCHAR give 7 (COLLATION 5 + maxlen USHORT).
  (TIMEN/DATETIME2N/DATETIMEOFFSETN give 1 (scale) and DATEN gives 0, but these are not 7.1.)

#### text / ntext / image in ROW (2.2.7.20, outside this range; included for completeness)

Grammar (lines 7166-7178, partially garbled): `ColumnData = [TextPointer Timestamp] Data`, where
`TextPointer = B_VARBYTE` and `Timestamp = 8BYTE`.

```
non-NULL:  TP_LEN:BYTE (normally 0x10) | TEXTPTR[TP_LEN] | TIMESTAMP[8] | DATA_LEN:LONG LE | DATA[DATA_LEN]
NULL:      0x00                                    (TextPointer length 0; no timestamp, no length, no data)
```

The spec says "TextPointer and Timestamp MUST NOT be specified if the instance ... is a NULL instance (GEN_NULL)".
Read together with B_VARBYTE, NULL shows up on the wire as the single byte 0x00 (the TextPointer
length). This conflicts with the TOK-009 "NULL = 0xFFFFFFFF" wording, which applies to the length field when no text pointer is
used (for example RPC parameters, which have no TextPointer: `DATA_LEN:LONG` = 0xFFFFFFFF for NULL).

---

## Requirements

### VER-001
- Section: 1.7 (line 861)
- Quote: "In TDS 7.x, the explicit version is negotiated as part of the LOGIN7 message data stream, as described in section 2.2.6.4."
- Applies to 7.1 client: emit
- Test: `packets.login7_negotiates_tds_7_1_revision_1`: LOGIN7 TDSVersion bytes are `01 00 00 71`.
- Disposition: test

### VER-002
- Section: 1.7 (line 873)
- Quote: "Note After a protocol feature is introduced, subsequent versions of the TDS protocol support that feature until that feature is removed."
- Applies to 7.1 client: interpretive rule: anything "introduced in TDS 7.2/7.3/7.4/8.0" is absent from 7.1; anything "removed in TDS 7.2" is present in 7.1
- Test: none; it decides which other entries apply.
- Disposition: n/a: informative (rule for reading the version annotations; applied throughout the catalog)

### VER-003
- Section: 1.7 (lines 864-868)
- Quote: "In TDS 8.0, the explicit version must be identified from the TLS handshake by using an Application-Layer Protocol Negotiation (ALPN) TLS extension [RFC7301]. ... Version information sent in the LOGIN7 message data that is later in the flow does not have to be specified and should be ignored by both the client and server."
- Applies to 7.1 client: not-7.1 (TDS 8.0 only). Checked negatively: a 7.1 client does not start with a TLS ClientHello.
- Test: `packets.first_bytes_are_a_tds_packet_not_a_tls_handshake`: the first packet is PRELOGIN (18) or LOGIN7 (16).
- Disposition: test

### VER-004
- Section: 1.7 (lines 893-895)
- Quote: "Channel encryption: In TDS 7.x, the encryption behavior that is used for the TDS session is negotiated in the initial messages exchanged by the client and the server."
- Applies to 7.1 client: both (via PRELOGIN, 2.2.6.5). A client without TLS still negotiates: ENCRYPTION = ENCRYPT_NOT_SUP.
- Test: `packets.encryption_is_negotiated_in_prelogin` (deviation DEV-PRELOGIN: no PRELOGIN is sent).
- Disposition: test

### VER-005
- Section: 1.9 (lines 920-923)
- Quote: "Default SQL Server instance TCP port 1433"
- Applies to 7.1 client: emit (default connection target). Added in the packets sweep.
- Test: `packets.default_port_is_1433`: a connection made without a port goes to port 1433.
- Disposition: test

### PKT-001
- Section: 2.2.3 (lines 1235-1237)
- Quote: "A message can consist of one or more packets. A packet always includes a packet header and is usually followed by packet data that contains the message. Each new message starts in a new packet."
- Applies to 7.1 client: both
- Test: emit: `packets.large_batch_is_split_into_packets_of_the_negotiated_size`, `packets.login7_is_split_when_larger_than_the_requested_packet_size` (each message decodes exactly from its own packets). parse: `packets.response_spanning_many_packets_is_reassembled`.
- Disposition: test

### PKT-002
- Section: 2.2.3 (lines 1242-1253)
- Quote: "At login time, clients MAY specify a requested "packet" size as part of the LOGIN7 (section 2.2.6.4) message stream. ... Server acknowledgment of changes in the negotiated packet size is transmitted back to the client via ENVCHANGE (section 2.2.7.9) token stream. The negotiated packet size is the maximum value that can be specified in the Length packet header field"
- Applies to 7.1 client: both
- Test: `packets.envchange_packet_size_applies_from_the_next_message` (1024), `packets.larger_negotiated_packet_size_is_used` (8192), `packets.odd_negotiated_packet_size_splits_inside_a_character` (1023), `packets.login7_is_split_when_larger_than_the_requested_packet_size` (512 before negotiation).
- Disposition: test

### PKT-003
- Section: 2.2.3 (lines 1255-1260)
- Quote: "Starting with TDS 7.3, the following behavior MUST also be enforced. For requests sent to the server larger than the current negotiated "packet" size, the client MUST send all but the last packet with a total number of bytes equal to the negotiated size. ... If any of the preceding packets are sent with a length less than the negotiated packet size, the server SHOULD disconnect the client when the next network payload arrives."
- Applies to 7.1 client: not-7.1 (introduced in TDS 7.3). The fake server records a short non-final packet as an advisory, not a failure.
- Test: tdslite fills non-final packets anyway; `packets.large_batch_is_split_into_packets_of_the_negotiated_size` checks it.
- Disposition: n/a: not in TDS 7.1 (introduced in 7.3); checked as an advisory

### PKT-004
- Section: 2.2.3 (lines 1232-1241)
- Quote: "A packet is the unit written or read at one time. ... In practice, both the client and server will try to read a packet full of data. They will pick out the header to see how much more (or less) data there is in the communication."
- Applies to 7.1 client: both (descriptive; the testable content: every client write is exactly one packet, and the client reads by the header Length, whatever the transport chunking). Added in the packets sweep.
- Test: `packets.each_packet_is_written_as_one_unit`, `packets.response_delivered_one_byte_at_a_time`.
- Disposition: test

### HDR-001
- Section: 2.2.3.1 (lines 1265-1267)
- Quote: "The packet header precedes all data within the packet. It is always 8 bytes in length. Most importantly, the packet header states the Type (section 2.2.3.1.1) and Length (section 2.2.3.1.3) of the entire packet."
- Applies to 7.1 client: both
- Test: emit: the fake server parses every client packet as 8-byte header + data. parse: `packets.response_packet_with_length_below_header_size_is_rejected` (Length 4).
- Disposition: test

### HDR-002
- Section: 2.2.3.1.1 (lines 1273-1290)
- Quote: "Type defines the type of message. Type is a 1-byte unsigned char." Table: 1 SQL batch, 2 Pre-TDS7 Login, 3 RPC, 4 Tabular result, 5 Unused, 6 Attention signal (no data), 7 Bulk load data, 8 Federated Authentication Token, 9-13 Unused, 14 Transaction manager request, 15 Unused, 16 TDS7 Login, 17 SSPI, 18 Pre-Login.
- Applies to 7.1 client: both. tdslite sends 16, 1 and 3 (no PRELOGIN, Attention, SSPI, bulk load or TM requests; see DEV-PRELOGIN, DEV-ATTENTION, DEV-UPPER-EVENTS).
- Test: `packets.login7_uses_packet_type_16`, `packets.sql_batch_uses_packet_type_1`, `packets.rpc_uses_packet_type_3`; the fake server rejects any other client type, and a type change within a message.
- Disposition: test

### HDR-003
- Section: 2.2.3.1.1 (lines 1292-1294)
- Quote: "If an unknown Type is specified, the message receiver SHOULD disconnect the connection. If a valid Type is specified, but is unexpected (per section 3), the message receiver SHOULD disconnect the connection. This applies to both the client and the server."
- Applies to 7.1 client: parse (SHOULD)
- Test: `packets.unexpected_server_packet_type_disconnects` (type 1), `packets.unknown_server_packet_type_disconnects` (type 5); deviation DEV-UNEXPECTED-TYPE (the packet data is ignored, the connection stays open).
- Disposition: test

### HDR-004
- Section: 2.2.3.1.1 (lines 1307-1326)
- Quote: Table "Message type / Client or server message / Packet header type": Pre-Login Client 18; Login Client "16 + 17 (if Integrated authentication)"; Federated Authentication Token Client 8; SQL Batch Client 1; Bulk Load Client 7; RPC Client 3; Attention Client 6; Transaction Manager Request Client 14; every server message (Pre-Login Response, Login Response, Row Data, Return Status, Return Parameters, Response Completion, Error and Info, Attention Acknowledgement, ...) 4.
- Applies to 7.1 client: both. Integrated authentication (17) is optional and not implemented. Every server message in the harness is type 4.
- Test: the per-type tests above; server type 4 is what every other test receives.
- Disposition: test

### HDR-005
- Section: 2.2.3.1.2 (lines 1330-1339; the value column of the table is shifted one row in the text extraction, reconstructed as 0x00 normal, 0x01 EOM, 0x02 IGNORE, 0x08 RESETCONNECTION, 0x10 RESETCONNECTIONSKIPTRAN)
- Quote: "Status is a bit field used to indicate the message state. Status is a 1-byte unsigned char." ... "End of message (EOM). The packet is the last packet in the whole request."
- Applies to 7.1 client: both. Emit: EOM on the last packet of every message. Parse: a server message ends at the packet with EOM.
- Test: `packets.single_packet_message_has_eom_and_exact_length`, `packets.status_of_every_client_packet_is_normal_or_eom_only`, `packets.non_final_server_packet_with_unused_status_bits_is_not_eom`, `packets.response_spanning_many_packets_is_reassembled`.
- Disposition: test

### HDR-006
- Section: 2.2.3.1.2 (line 1339)
- Quote: "(From client to server) Ignore this event (0x01 MUST also be set)." [0x02]
- Applies to 7.1 client: emit. tdslite never cancels a partly sent request, so it never sets IGNORE; checked: no client packet has 0x02.
- Test: `packets.status_of_every_client_packet_is_normal_or_eom_only`.
- Disposition: test

### HDR-007
- Section: 2.2.3.1.2 (lines 1341-1360)
- Quote: "RESETCONNECTION (Introduced in TDS 7.1) (From client to server) Reset this connection before processing event. Only set for event types Batch, RPC, or Transaction Manager request. If clients want to set this bit, it MUST be part of the first packet of the message. ... This bit SHOULD be ignored if it is set in a packet that is not the first packet of the message. This status bit MUST NOT be set in conjunction with the RESETCONNECTIONSKIPTRAN bit." [0x08]
- Applies to 7.1 client: emit, optional (connection reset is not implemented by tdslite). Checked: never set.
- Test: `packets.status_of_every_client_packet_is_normal_or_eom_only`.
- Disposition: test

### HDR-008
- Section: 2.2.3.1.2 (lines 1362-1370)
- Quote: "RESETCONNECTIONSKIPTRAN (Introduced in TDS 7.3) ... This status bit MUST NOT be set in conjunction with the RESETCONNECTION bit." [0x10]
- Applies to 7.1 client: not-7.1 (introduced in TDS 7.3). Checked negatively: never set.
- Test: `packets.status_of_every_client_packet_is_normal_or_eom_only`.
- Disposition: test

### HDR-009
- Section: 2.2.3.1.2 (line 1372)
- Quote: "All other bits are not used and MUST be ignored."
- Applies to 7.1 client: both. Emit: sent as 0. Parse: ignored.
- Test: `packets.status_of_every_client_packet_is_normal_or_eom_only` (emit), `packets.undefined_status_bits_from_server_are_ignored` (0x85 is EOM), `packets.non_final_server_packet_with_unused_status_bits_is_not_eom` (0x84 is not EOM).
- Disposition: test

### HDR-010
- Section: 2.2.3.1.3 (lines 1376-1378)
- Quote: "Length is the size of the packet including the 8 bytes in the packet header. It is the number of bytes from the start of this header to the start of the next packet header. Length is a 2-byte, unsigned short and is represented in network byte order (big-endian)."
- Applies to 7.1 client: both
- Test: `packets.single_packet_message_has_eom_and_exact_length` ("SELECT 1": Length `00 18`), `packets.header_is_big_endian_and_payload_little_endian`; parse: every multi-packet response test.
- Disposition: test

### HDR-011
- Section: 2.2.3.1.3 (lines 1380-1381)
- Quote: "The Length value MUST be greater than or equal to 512 bytes and smaller than or equal to 32,767 bytes. The default value is 4,096 bytes."
- Applies to 7.1 client: both. AMBIGUOUS: read literally it forbids every short final packet. Resolved as a bound on the (negotiated) packet size, which is the maximum Length; final packets may be short (every SQL Server response has them).
- Test: `packets.requested_packet_size_defaults_to_4096`, `packets.login7_is_split_when_larger_than_the_requested_packet_size` (512), `packets.negotiated_packet_size_above_32767_is_not_used`, `packets.short_final_server_packet_is_accepted`. (Out-of-range requested sizes are refused: login area, c02.)
- Disposition: test

### HDR-012
- Section: 2.2.3.1.3 (lines 1383-1385)
- Quote: "Starting with TDS 7.3, the Length MUST be the negotiated packet size when sending a packet from client to server, unless it is the last packet of a request (that is, the EOM bit in Status is ON) or the client has not logged in."
- Applies to 7.1 client: not-7.1 (introduced in TDS 7.3). See PKT-003.
- Test: advisory in the fake server.
- Disposition: n/a: not in TDS 7.1 (introduced in 7.3); checked as an advisory

### HDR-013
- Section: 2.2.3.1.4 (lines 1389-1393)
- Quote: "SPID is the process ID on the server, corresponding to the current connection. ... It is provided for debugging purposes. The client MAY send the SPID value to the server. If the client does not, then a value of 0x0000 SHOULD be sent to the server. This is a 2-byte value and is represented in network byte order (big-endian)."
- Applies to 7.1 client: both. Emit: 0x0000, or (MAY) the SPID the server sent; LOGIN7 can only carry 0x0000. tdslite does not echo it. Parse: informational only.
- Test: `packets.spid_is_zero_and_window_is_zero`, `packets.server_spid_packetid_and_window_values_are_not_validated` (server SPID 0x0035).
- Disposition: test

### HDR-014
- Section: 2.2.3.1.5 (lines 1397-1400; note <7>)
- Quote: "PacketID is a 1-byte, unsigned char. Each time packet data is sent, the value of PacketID is incremented by 1, modulo 256. This allows the receiver to track the sequence of TDS packets for a given message. This value is currently ignored."
- Applies to 7.1 client: both. Emit: +1 per packet, wrapping 255 to 0. Parse: not validated.
- Test: `packets.packet_id_increments_within_a_message`, `packets_big_buffer.packet_id_wraps_modulo_256` (deviation DEV-PACKETID: always 0); the fake server checks every multi-packet message. Parse: `packets.server_spid_packetid_and_window_values_are_not_validated`.
- Disposition: test

### HDR-015
- Section: 2.2.3.1.6 (lines 1404-1405)
- Quote: "This 1 byte is currently not used. This byte SHOULD be set to 0x00 and SHOULD be ignored by the receiver."
- Applies to 7.1 client: both
- Test: `packets.spid_is_zero_and_window_is_zero`, `packets.server_spid_packetid_and_window_values_are_not_validated` (Window 0xFF); the fake server checks every packet.
- Disposition: test

### HDR-016
- Section: 2.2.3.2 (lines 1411-1426)
- Quote: "Because each new message MUST always begin within a new packet, a message that spans more than one packet only occurs if the data to be sent exceeds the maximum packet data size, which is computed as (negotiated packet size - 8 bytes) ... If a stream spans more than one packet, then the EOM bit of the packet header Status (section 2.2.3.1.2) code MUST be set to 0 for every packet header. The EOM bit MUST be set to 1 in the last packet to signal that the stream ends. In addition, the PacketID field of subsequent packets MUST be incremented as defined in section 2.2.3.1.5."
- Applies to 7.1 client: both
- Test: `packets.message_of_exactly_the_maximum_packet_data_size_is_one_packet` (4088 bytes: one packet; 4090: 4096 + 10), `packets.large_batch_is_split_into_packets_of_the_negotiated_size`, `packets.odd_negotiated_packet_size_splits_inside_a_character`, `packets.packet_id_increments_within_a_message` (DEV-PACKETID).
- Disposition: test

### HDR-017
- Section: 2.2.3.1.1 (lines 1294-1297), notes <5>, <6> (lines 13779-13782)
- Quote: "For example, the server could disconnect the connection if the server receives a message with Type equal 16 when the connection is already logged in." / <5> "Only legacy clients that support SQL Server versions that were released prior to SQL Server 7.0 can use Pre-TDS7 Login." / <6> "Only clients that support SQL Server 7.0 or later can use TDS7 Login."
- Applies to 7.1 client: emit: the client sends only types that are expected in its state: no LOGIN7 on a logged-in connection, never type 2. Added in the packets sweep.
- Test: `packets.no_login7_on_a_logged_in_connection` (a second login uses a new connection), `packets.first_bytes_are_a_tds_packet_not_a_tls_handshake`.
- Disposition: test

### GRM-001
- Section: 2.2.5.1 (line 1702)
- Quote: "All integer types are represented in reverse byte order (little-endian) unless otherwise specified."
- Applies to 7.1 client: both. The packet header Length and SPID are the specified big-endian exceptions.
- Test: `packets.header_is_big_endian_and_payload_little_endian` (LOGIN7 Length field LE; DONE row count `05 01 00 00` = 261).
- Disposition: test

### GRM-002
- Section: 2.2.5.1 (lines 1599-1664)
- Quote: "BYTE: An unsigned single byte (8-bit) value. ... USHORT: An unsigned 2-byte (16-bit) value. ... LONG: A signed 4-byte (32-bit) value. ... USHORTCHARBINLEN: ... The range is 0 to 8000. ... LONGLEN: A signed 4-byte (32-bit) value representing the length of the associated data."
- Applies to 7.1 client: both (definitions)
- Test: each field that uses these types is tested where it is defined (DT-*, VAL-*, TOK-*, LGN-*).
- Disposition: n/a: informative (type definitions; every field built from them is tested under its own entry)

### GRM-003
- Section: 2.2.5.1 (lines 1672-1685)
- Quote: "GEN_NULL: A single byte (8-bit) value representing a NULL value. GEN_NULL = %x00" / "CHARBIN_NULL = (%xFF %xFF) / (%xFF %xFF %xFF %xFF)"
- Applies to 7.1 client: both (definitions)
- Test: the NULL encodings are tested under the data type entries (datatypes area, c07).
- Disposition: n/a: informative (definitions; NULL encodings are tested under the DT/VAL entries)

### GRM-004
- Section: 2.2.5.1 (lines 1687-1695, 1704-1705)
- Quote: "FRESERVEDBIT fields SHOULD be set to %b0 and MUST be ignored on receipt." / "FRESERVEDBYTE fields SHOULD be set to %x00 and MUST be ignored on receipt."
- Applies to 7.1 client: both
- Test: `packets.reserved_bits_are_sent_as_zero_and_ignored_on_receipt` (LOGIN7 byte 27 sent as 0; a collation with its FRESERVEDBIT set still parses).
- Disposition: test

### GRM-005
- Section: 2.2.5.1 (lines 1697-1698), 2.2 (lines 986-989)
- Quote: "UNICODECHAR: A single Unicode character in UCS-2 encoding"
- Applies to 7.1 client: both. A UTF-16 surrogate pair is two UCS-2 code units, passed through unchanged.
- Test: `packets.ucs2_surrogate_pairs_pass_through_unchanged` (U+1F600 in a batch and in an NVARCHAR value).
- Disposition: test

### GRM-006
- Section: 2.2.5.1.1 (lines 1709-1724)
- Quote: "the bit array will be arranged in least significant bit order ... the first listed flag is placed in the least significant bit position ... If the rule contains 16 bits, then the order of the bits observed on the wire will follow the little-endian byte ordering ... F7F6F5F4F3F2F1F0 F15F14F13F12F11F10F9F8."
- Applies to 7.1 client: both (LOGIN7 option flags, COLMETADATA Flags, DONE Status, RPC option flags, collation flags)
- Test: `packets.sixteen_bit_flags_are_little_endian_lsb_first` (DONE Status `10 00` = DONE_COUNT, `00 01` = DONE_SRVERROR), `packets.login7_option_flags_declare_little_endian_and_ieee_floats`.
- Disposition: test

### APXA-001
- Section: notes <1> (lines 13718-13739), <17> (lines 13836-13865), <63> (lines 14070-14094); all three tables are column-garbled, reconstructed by row order
- Quote: <17>: "SQL Server 2000 0x00000071 / SQL Server 2000 SP1 0x01000071 / ..." <63> "values in network transfer format": client to server 0x00000071 (7.1), 0x01000071 (7.1 Rev 1); server to client 0x07010000 (7.1), 0x71000001 (7.1 Rev 1).
- Applies to 7.1 client: both. "Network transfer format" = the bytes in wire order: the client sends `01 00 00 71`; LOGINACK carries `71 00 00 01` (Rev 1) or `07 01 00 00` (7.1). The client accepts both 7.1 forms. (What a client does with a LOGINACK naming a higher version is not specified, so it is not tested.)
- Test: `packets.login7_negotiates_tds_7_1_revision_1`, `packets.both_71_loginack_version_forms_are_accepted`.
- Disposition: test

### APXA-002
- Section: note <44> (lines 13971-13999)
- Quote: "If the client TDS level is 7.0 or 7.1, DoneRowCount is always LONG. If the client TDS level is 7.2, 7.3.A, 7.3.B, 7.4, or 8.0, the DoneRowCount can be LONG or ULONGLONG, depending on which version of the server the client is connecting to."
- Applies to 7.1 client: parse. DONE, DONEPROC and DONEINPROC bodies are 8 bytes in 7.1.
- Test: `packets.done_row_count_is_a_long_for_71_clients` (a second DONE right after a 4-byte row count).
- Disposition: test

### APXA-003
- Section: note <7> (lines 13787-13790)
- Quote: "Depending on the message type and provider ... PacketID values start with either 0 or 1, which is an implementation choice. The .NET Framework Data Provider for SQL Server uses 1."
- Applies to 7.1 client: both
- Test: `packets.packet_id_increments_within_a_message` (first PacketID is 0 or 1; deviation DEV-PACKETID for the increment).
- Disposition: test

### APXA-004
- Section: notes <11>, <13>, <15>
- Quote: (pointer to DT-001, VAR-003, AHD-003)
- Applies to 7.1 client: as in the referenced entries
- Test: none here.
- Disposition: n/a: informative (cross-reference; the requirements are DT-001, VAR-003 and AHD-003 in the datatypes and requests areas)

### APXA-005
- Section: notes <36>, <41> (lines 13940-13962)
- Quote: "The fNoMetaData flag is supported only by SQL Server 7.0, SQL Server 2000, ..." / "The NoMetaData parameter is supported only by SQL Server 7.0, SQL Server 2000, ..."
- Applies to 7.1 client: parse, only after the client sets fNoMetaData in an RPC, which tdslite never does (RPC OptionFlags are 0, checked in the requests area).
- Test: none.
- Disposition: n/a: optional feature tdslite does not implement: RPC fNoMetaData

### APXA-006
- Section: notes <18>, <19> (lines 13867-13870)
- Quote: "The value "1" for fByteOrder is supported only by SQL Server 7.0." / "SQL Server assumes fFloat to be FLOAT_IEEE_754 and ignores the other settings."
- Applies to 7.1 client: emit: LOGIN7 OptionFlags1 fByteOrder = 0 and fFloat = 0 (IEEE 754).
- Test: `packets.login7_option_flags_declare_little_endian_and_ieee_floats`.
- Disposition: test

### APXA-007
- Section: notes <49>, <50> (lines 14011-14014)
- Quote: "SQL Server does not raise system errors with severities of 0 through 9." / "For compatibility reasons, SQL Server converts severity 10 to severity 0 before returning the error information to the calling application."
- Applies to 7.1 client: parse: an INFO of class 0 is informational; an ERROR of class 11 or more is an error.
- Test: `packets.severity_0_is_informational_and_11_is_an_error` (the client classifies the class-0 INFO as informational and the class-11 ERROR as an error).
- Disposition: test

### APXA-008
- Section: note <63> footnote (lines 14091-14092)
- Quote: "SQL Server 2008 TDS version 0x03000A73 does not include support for NBCROW and fSparseColumnSet."
- Applies to 7.1 client: not-7.1 (NBCROW is 7.3)
- Test: none.
- Disposition: n/a: not in TDS 7.1 (NBCROW and fSparseColumnSet are 7.3)

### APXB-001
- Section: note <1> (lines 13708-13765; column-garbled)
- Quote: TDS version / SQL Server version table: 7.0 = SQL Server 7.0; 7.1 = SQL Server 2000; 7.1 Revision 1 = SQL Server 2000 SP1; 7.2 = 2005; 7.3.A = 2008; 7.3.B = 2008 R2; 7.4 = 2012 and later; 8.0 = 2022.
- Applies to 7.1 client: informative. Note: <1> lists the LATEST version per product; the earliest version a product accepts is "in the product documentation", so whether a given server still accepts 7.1 is outside the spec.
- Test: the version values themselves are tested under VER-001 and APXA-001.
- Disposition: n/a: informative (product/version mapping; version values tested under VER-001, APXA-001)

### APXB-002
- Section: notes <17>, <63>
- Quote: (pointer to LGN-008)
- Applies to 7.1 client: as LGN-008
- Test: none here.
- Disposition: n/a: informative (cross-reference to LGN-008, login area; see also APXA-001)

### APXB-003
- Section: notes <18>-<22>
- Quote: (pointer to LGN-013, LGN-015, LGN-021, LGN-026, LGN-031)
- Applies to 7.1 client: as in the referenced entries
- Test: none here (APXA-006 covers <18>/<19>).
- Disposition: n/a: informative (cross-reference to the LGN entries, login area)

### APXB-004
- Section: notes <23>-<31>
- Quote: FeatureExt items that various SQL Server versions do not support.
- Applies to 7.1 client: not-7.1 (FeatureExt is 7.4)
- Test: none.
- Disposition: n/a: not in TDS 7.1 (FEATUREEXT introduced in 7.4)

### APXB-005
- Section: notes <32>-<35>
- Quote: <32> FEDAUTHREQUIRED not supported by SQL Server; <33> ENCRYPT_EXT ignored; <34> ENCRYPT_CLIENT_CERT Linux-only; <35> INSTOPT "MSSQLServer" handling.
- Applies to 7.1 client: server-only (describe SQL Server PRELOGIN behaviour; FEDAUTHREQUIRED is 7.4). PRELOGIN itself: DEV-PRELOGIN.
- Test: none.
- Disposition: n/a: server-only (SQL Server PRELOGIN handling)

### APXB-006
- Section: notes <36>, <37>
- Quote: <36> fNoMetaData (see APXA-005); <37> EnclavePackage.
- Applies to 7.1 client: <36> as APXA-005; <37> not-7.1
- Test: none.
- Disposition: n/a: optional feature tdslite does not implement: RPC fNoMetaData; EnclavePackage is not in TDS 7.1

### APXB-007
- Section: notes <64>, <65>
- Quote: timer defaults (pointer to STM-004)
- Applies to 7.1 client: as STM-004
- Test: none here.
- Disposition: n/a: informative (cross-reference to STM-004, statemachine area)

### APXB-008
- Section: note <7> (lines 13787-13790)
- Quote: "PacketID values start with either 0 or 1, which is an implementation choice. The .NET Framework Data Provider for SQL Server uses 1." All examples in section 4 use PacketID 0x01 for single-packet messages.
- Applies to 7.1 client: both (same as APXA-003)
- Test: `packets.packet_id_increments_within_a_message`.
- Disposition: test
