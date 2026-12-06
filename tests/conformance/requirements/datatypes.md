# Requirements: datatypes

Extracted from [MS-TDS] rev 33.0 (`extras/docs/ms-tds-r33.0.pdf`). Each entry ends with a
`Disposition` line, checked by `tools/coverage.py`:

- `test`: one or more tests cite this ID in `TDS_SPEC` (deviations included).
- `n/a: <reason>`: does not bind tdslite as a TDS 7.1 client (not in 7.1, server-only,
  feature tdslite does not implement). Say which.
- `untestable: <reason>`: binds the client but cannot be observed through the harness.

Scope: MS-TDS 2.2.5.1.2, 2.2.5.2, 2.2.5.4, 2.2.5.5 (except TVP, 2.2.5.5.5) and 2.2.5.6, plus
appendix notes <9>, <10>, <13>, <15>. The 2.2.5.1 general rules are in packets.md (GRM), ALL_HEADERS
(2.2.5.3) and TVP in requests.md, the encryption key rule (2.2.5.7) in login.md and the token
list (2.2.5.8) in tokens.md. Tests: `c07_datatypes.cpp` (parse) and `c07b_datatypes_emit.cpp` (emit).

## 2.2.5.1.2 Collation

### COL-001
- Section: 2.2.5.1.2 (lines 1739-1755). The grammar block is garbled; reconstructed from the surrounding text.
- Quote: "LCID = 20BIT ... fIgnoreCase = BIT fIgnoreAccent = BIT fIgnoreWidth = BIT fIgnoreKana = BIT fBinary = BIT fBinary2 = BIT fUTF8 = BIT ... Version = 4BIT  SortId = BYTE  COLLATION = LCID ColFlags Version SortId"
- Applies to 7.1 client: both. Parse: COLMETADATA (and RETURNVALUE, ENVCHANGE type 7). Emit: RPC TYPE_INFO for character parameters (tdslite sends 00 00 00 00 00, the raw collation of COL-004). The reconstructed bit order is ColFlags = fIgnoreCase fIgnoreAccent fIgnoreKana fIgnoreWidth fBinary fBinary2 fUTF8 FRESERVEDBIT.
- Test idea: the fake server sends collation `09 04 D0 00 34`: LCID 0x0409; ColFlags 0x0D = fIgnoreCase|fIgnoreKana|fIgnoreWidth (bits 20-27 of the little-endian DWORD: the high nibble of byte 2 and the low nibble of byte 3); Version 0; SortId 0x34. tdslite does not decode character data (it delivers raw bytes and skips the collation), so the observable requirement is that exactly 5 bytes are consumed for every character type.
- Disposition: test

### COL-002
- Section: 2.2.5.1.2 (lines 1757-1761)
- Quote: "A SQL collation is one of a predefined set of sort orders. The sort orders are identified with non-zero SortId values described by [MSDN-SQLCollation]. For a SortId==0 collation, the LCID bits correspond to a LocaleId as defined by the National Language Support (NLS) functions."
- Applies to 7.1 client: parse. Defines the meaning of SortId and LCID. tdslite delivers char/varchar/text bytes undecoded, so the requirement on it is that no LCID/SortId value disturbs parsing.
- Test idea: SortId=0 with LCID 0x0419 (Russian) means varchar bytes should decode as CP1251. SortId=0x34 means the code page comes from the SortId (CP1252).
- Disposition: test

### COL-003
- Section: 2.2.5.1.2 (line 1765)
- Quote: "ColFlags is represented in least significant bit order."
- Applies to 7.1 client: parse
- Test idea: byte 3 bit 0 (0x10 of byte index 2 in the packed 5-byte layout) is fIgnoreCase.
- Disposition: test

### COL-004
- Section: 2.2.5.1.2 (line 1767)
- Quote: "A COLLATION value of 0x00 00 00 00 00 specifies a request for the use of raw collation."
- Applies to 7.1 client: both
- Test idea: if the client sends RPC character parameters with an all-zero collation, the server treats it as raw. Parse: an all-zero collation in COLMETADATA must not crash the code-page lookup. Fall back to a default or to binary.
- Disposition: test

### COL-005
- Section: Appendix <10> (lines 13802-13804)
- Quote: "Version can be of value 0, 1, 2, or 3. A value of 0 denotes collations introduced in SQL Server 2000. A value of 1 denotes collations introduced in SQL Server 2005. A value of 2 denotes collations introduced in SQL Server 2008. A value of 3 denotes collations introduced in SQL Server 2017."
- Applies to 7.1 client: parse (a 7.1 / SQL 2000 server emits Version 0. A newer server talking 7.1 may still emit other versions; outside-range line 3587 says TDS 7.2-and-earlier clients may not "properly handle collations introduced after TDS 7.2")
- Test idea: collation with Version nibble = 2 must not crash. Treat it as unknown or use the LCID.
- Disposition: test

### COL-006
- Section: 2.2.5.1.2 (lines 1745-1747) + Appendix <30>/<59>
- Quote: "fUTF8 = BIT" / "<59> ... The UTF8_SUPPORT feature extension is not supported by SQL Server 7.0, SQL Server 2000, ..."
- Applies to 7.1 client: not-7.1 (UTF-8 collations need the UTF8_SUPPORT feature extension, which is 7.4 FeatureExt). In 7.1 the bit should be 0. fBinary2 has no version annotation in this range.
- Test idea: optional. The fake server sets fUTF8=1 in a 7.1 session, and the test documents the client's behavior.
- Disposition: test

### COL-007
- Section: Appendix <10> (lines 13806-13814)
- Quote: "querying for the LOCALE_IDEFAULTANSICODEPAGE locale information constant retrieves the code page information for the given locale. ... for SQL collations with non-Unicode data, the SortId is used to derive comparison information flags"
- Applies to 7.1 client: informative (appendix note on mapping a collation to a code page; only matters to a client that transcodes character data)
- Test idea: a table-driven test of LCID-to-code-page mapping for common LCIDs (0x0409 to 1252, 0x0411 to 932, 0x0804 to 936, 0x0419 to 1251).
- Disposition: n/a: informative (code-page lookup for a client that transcodes character data; tdslite delivers character data undecoded)

## 2.2.5.2 Data stream types

### STR-001
- Section: 2.2.5.2.1 (lines 1771-1776)
- Quote: "Unknown length data streams can be used by tokenless data streams. ... The number of bytes within the data stream is defined in the packet header ... BYTESTREAM = *BYTE  UNICODESTREAM = *(2BYTE)"
- Applies to 7.1 client: emit (the SQL batch is a UNICODESTREAM)
- Test idea: the SQL batch payload length is even and equals 2 x the number of chars.
- Disposition: test

### STR-002
- Section: 2.2.5.2.2 (lines 1785-1792)
- Quote: "If the length field is zero, then no data follows the length field. B_VARCHAR = BYTELEN *CHAR  US_VARCHAR = USHORTLEN *CHAR  Note that the lengths of B_VARCHAR and US_VARCHAR are given in Unicode characters."
- Applies to 7.1 client: both
- Test idea: COLMETADATA ColName `03 61 00 62 00 63 00` gives "abc". RPC ProcName US_VARCHAR `06 00` + 12 bytes for "sp_foo".
- Disposition: test

### STR-003
- Section: 2.2.5.2.2 (lines 1802-1809)
- Quote: "If the value of the length field is zero, then no data follows the length field. B_VARBYTE = BYTELEN *BYTE  US_VARBYTE = USHORTLEN *BYTE  L_VARBYTE = LONGLEN *BYTE"
- Applies to 7.1 client: both. Lengths here are in bytes.
- Test idea: TextPointer B_VARBYTE `10` + 16 bytes. LOGINACK ProgName etc. are covered by other catalogs.
- Disposition: test

### STR-004
- Section: 2.2.5.2.3 (lines 1826-1838)
- Quote: "If the data type ... is of type SSVARIANTTYPE, TEXTTYPE, NTEXTTYPE, or IMAGETYPE, the integer length is LONGLEN. If the data type is BIGCHARTYPE, BIGVARCHARTYPE, NCHARTYPE, NVARCHARTYPE, BIGBINARYTYPE, or BIGVARBINARYTYPE, the integer length is USHORTCHARBINLEN. For all other data types, the integer length is BYTELEN."
- Applies to 7.1 client: both
- Test idea: the client must use a 4-byte length for text/ntext/image (and sql_variant), 2 bytes for 0xA5/0xA7/0xAD/0xAF/0xE7/0xEF, and 1 byte for 0x26/0x68/0x6A/0x6C/0x6D/0x6E/0x6F/0x24/0x2F/0x27/0x2D/0x25/0x37/0x3F. Fuzz each type with the wrong width and expect clean failure.
- Disposition: test

### STR-005
- Section: 2.2.5.2.3 (lines 1845-1852)
- Quote: "For variable-length types, with the exception of PLP ..., the TYPE_VARLEN value defines the length of the data to follow. ... For fixed-length types, the TYPE_VARLEN rule is not present. In these cases, the number of bytes to be read is determined by the TYPE_INFO rule. For example, if "INT2TYPE" is specified ... 2 bytes are read"
- Applies to 7.1 client: parse. CONFLICTS with DT-004, which says TYPE_VARBYTE for fixed types has a BYTELEN. Resolved: ROW values of fixed-length types have NO length prefix (the reading of this section, and what SQL Server sends); the harness sends none.
- Test idea: ROW for an INT2TYPE column = `D1 2A 00` gives 42. The client must not consume a length byte.
- Disposition: test

### STR-006
- Section: 2.2.5.2.3 (lines 1854-1866)
- Quote: "The 2-byte CHARBIN_NULL rule is used for BIGCHARTYPE, BIGVARCHARTYPE, NCHARTYPE, NVARCHARTYPE, BIGBINARYTYPE, and BIGVARBINARYTYPE types, and the 4-byte CHARBIN_NULL rule is used for TEXTTYPE, NTEXTTYPE, and IMAGETYPE. The GEN_NULL rule applies to all other types aside from PLP"
- Applies to 7.1 client: both
- Test idea: RPC NULL parameters: BIGVARCHAR is `A7 40 1F <coll5> FF FF`. NTEXT is `63 <maxlen4> <coll5> FF FF FF FF`. INTN is `26 04 00`.
- Disposition: test

### STR-007
- Section: 2.2.5.2.3 (lines 1868-1902)
- Quote: "Partially length-prefixed bytes (PARTLENTYPE), introduced in TDS 7.2, ... PLP_NULL = %xFFFFFFFFFFFFFFFF  UNKNOWN_PLP_LEN = %xFFFFFFFFFFFFFFFE  PLP_CHUNK = ULONGLEN 1*BYTE  PLP_TERMINATOR = %x00000000"
- Applies to 7.1 client: not-7.1 (introduced in TDS 7.2)
- Test idea: the client never emits max-length 0xFFFF for BIGVARCHAR/NVARCHAR/BIGVARBINARY parameters. If a server sends 0xFFFF in 7.1 COLMETADATA, the client should flag a protocol error.
- Disposition: test

## 2.2.5.4 Data type definitions

### DT-001
- Section: 2.2.5.4.1 (lines 2062-2064; note <13>)
- Quote: "NULLTYPE = 0x1F ; Null. There is no data associated with NULLTYPE." / <13>: "NULLTYPE can be sent to SQL Server (for example, in RPCRequest), but SQL Server never emits NULLTYPE data."
- Applies to 7.1 client: parse (tolerance; SQL Server never sends it) and optional emit (tdslite refuses NULLTYPE parameters). NOTE: tdslite defines NULLTYPE as 0x01, not 0x1F (DEV-NULLTYPE-VALUE).
- Test idea: the client may send an RPC param with TYPE_INFO `1F` and no value bytes. The fake server sends a COLMETADATA column of type 0x1F, followed by ROW with no bytes for that column. The client handles or rejects it cleanly.
- Disposition: test

### DT-002
- Section: 2.2.5.4.2 (lines 2068-2102)
- Quote: "INT1TYPE = %x30 ; TinyInt  BITTYPE = %x32 ; Bit  INT2TYPE = %x34 ; SmallInt  INT4TYPE = %x38 ; Int  DATETIM4TYPE = %x3A ; SmallDateTime  FLT4TYPE = %x3B ; Real  MONEYTYPE = %x3C ; Money  DATETIMETYPE = %x3D ; DateTime  FLT8TYPE = %x3E ; Float  MONEY4TYPE = %x7A ; SmallMoney  INT8TYPE = %x7F ; BigInt"
- Applies to 7.1 client: both. None of these carry an "introduced" tag, so all exist in 7.1. bigint arrived with SQL Server 2000 / 7.1.
- Test idea: a COLMETADATA with one column of each fixed type, plus a ROW with known values. The client decodes each one (see the value encodings).
- Disposition: test

### DT-003
- Section: 2.2.5.4.2 (lines 2079-2080)
- Quote: "DECIMALTYPE = %x37 ; Decimal (legacy support)  NUMERICTYPE = %x3F ; Numeric (legacy support)"
- Applies to 7.1 client: parse (tolerance). NOTE: these are listed under fixed-length types but are not in the FIXEDLENTYPE alternation. They do appear in BYTELEN_TYPE, and TYPE_INFO (2.2.5.6) requires PRECISION and SCALE for them. Treat them as BYTELEN + PRECISION + SCALE, the same as 0x6A/0x6C.
- Test idea: the fake server sends a column of type 0x37 with `37 05 09 02` (len 5, p 9, s 2) and value `05 01 39 30 00 00`. The client decodes 123.45.
- Disposition: test

### DT-004
- Section: 2.2.5.4.2 (lines 2104-2109)
- Quote: "Non-nullable values are returned using these fixed-length data types. For the fixed-length data types, the length of data is predefined by the type. There is no TYPE_VARLEN field in the TYPE_INFO rule for these types. In the TYPE_VARBYTE rule for these types, the TYPE_VARLEN field is BYTELEN, and the value is 1 for INT1TYPE/BITTYPE, 2 for INT2TYPE, 4 for INT4TYPE/DATETIM4TYPE/FLT4TYPE/MONEY4TYPE, and 8 for MONEYTYPE/DATETIMETYPE/FLT8TYPE/INT8TYPE."
- Applies to 7.1 client: both. CONFLICTS with STR-005. Resolved as in STR-005: the BYTELEN value given here is the implied data size, not a prefix on the wire. On emit, tdslite sends fixed-length types as their nullable counterparts (INT4 as INTN(4) + BYTELEN + value), which is valid in either reading.
- Test idea: same as STR-005. Also, an RPC param INT4TYPE must be encoded as `38` + 4 bytes.
- Disposition: test

### DT-005
- Section: 2.2.5.4.3 (lines 2126-2180). The table is garbled; reconstructed from the surrounding text.
- Quote: "GUIDTYPE = %x24 ; UniqueIdentifier ... INTNTYPE = %x26 ... DECIMALNTYPE = %x6A ; Decimal ... NUMERICNTYPE = %x6C ; Numeric ... BIGVARBINARYTYPE = %xA5 ; VarBinary ... TEXTTYPE = %x23 ; Text  IMAGETYPE = %x22 ; Image  NTEXTTYPE = %x63 ; NText  SSVARIANTTYPE = %x62 ; sql_variant (introduced in TDS 7.2)" (reconstructed name-to-value pairing; reconstructed from the surrounding text)
- Applies to 7.1 client: both
- Test idea: a COLMETADATA containing every 7.1 variable type. The client must parse each TYPE_INFO, consuming the correct byte count.
- Disposition: test

### DT-006
- Section: 2.2.5.4.3 (lines 2134-2137)
- Quote: "DATENTYPE = %x28 ; (introduced in TDS 7.3)  TIMENTYPE = %x29 ; (introduced in TDS 7.3)  DATETIME2NTYPE = %x2A ; (introduced in TDS 7.3)  DATETIMEOFFSETNTYPE = %x2B ; (introduced in TDS 7.3)"
- Applies to 7.1 client: not-7.1 (introduced in TDS 7.3). A 7.1 server returns date/time types as NVARCHAR.
- Test idea: the client must never emit 0x28-0x2B. If received in 7.1, it should be a clean error.
- Disposition: test

### DT-007
- Section: 2.2.5.4.3 (lines 2164-2165, 2177)
- Quote: "XMLTYPE = %xF1 ; XML (introduced in TDS 7.2)  UDTTYPE = %xF0 ; CLR UDT (introduced in TDS 7.2)" ... "SSVARIANTTYPE = %x62 ; sql_variant (introduced in TDS 7.2)"
- Applies to 7.1 client: XML/UDT: not-7.1. sql_variant: the spec tags it "introduced in TDS 7.2", but SQL Server 2000 (a 7.1 server) has sql_variant and returns it to 7.1 clients (e.g. SERVERPROPERTY()). Resolved: a 7.1 client must parse 0x62. tdslite does not (DEV-SSVARIANT).
- Test idea: the fake server sends a COLMETADATA column `62 49 1F 00 00` (sql_variant, maxlen 8009) and ROW value `06 00 00 00 38 00 2A 00 00 00` (len 6, basetype INT4, propbytes 0, value 42). The client returns 42 or a clean "unsupported type".
- Disposition: test

### DT-008
- Section: 2.2.5.4.3 (lines 2225-2226)
- Quote: "For DECIMALNTYPE and NUMERICNTYPE, the only valid lengths are 0x05, 0x09, 0x0D, and 0x11 for non-NULL instances."
- Applies to 7.1 client: both
- Test idea: a ROW decimal value with length 0x07 must be rejected. Emit: the client always sends 5/9/13/17 (for example decimal(18,0) value 1 is `09 01 01 00 00 00 00 00 00 00`).
- Disposition: test

### DT-009
- Section: 2.2.5.4.3 (lines 2228-2229)
- Quote: "For MONEYNTYPE, the only valid lengths are 0x04 and 0x08, which map to smallmoney and money SQL data types respectively."
- Applies to 7.1 client: both
- Test idea: MONEYN value length 0x04 decodes as smallmoney, 0x08 as money. Length 0x02 is rejected.
- Disposition: test

### DT-010
- Section: 2.2.5.4.3 (lines 2231-2232)
- Quote: "For DATETIMNTYPE, the only valid lengths are 0x04 and 0x08, which map to smalldatetime and datetime SQL data types respectively."
- Applies to 7.1 client: both
- Test idea: a DATETIMN column with maxlen 8 where a row sends length 4 (allowed by grammar): the client must decode based on the per-value length, not the maxlen.
- Disposition: test

### DT-011
- Section: 2.2.5.4.3 (lines 2234-2235)
- Quote: "For INTNTYPE, the only valid lengths are 0x01, 0x02, 0x04, and 0x08, which map to tinyint, smallint, int, and bigint SQL data types respectively."
- Applies to 7.1 client: both
- Test idea: INTN with length 0x08 decodes as int64. Length 0x03 is rejected.
- Disposition: test

### DT-012
- Section: 2.2.5.4.3 (lines 2237-2238)
- Quote: "For FLTNTYPE, the only valid lengths are 0x04 and 0x08, which map to 7-digit precision float and 15-digit precision float SQL data types respectively."
- Applies to 7.1 client: both
- Test idea: FLTN length 4 gives IEEE single, length 8 gives IEEE double.
- Disposition: test

### DT-013
- Section: 2.2.5.4.3 (line 2240)
- Quote: "For GUIDTYPE, the only valid lengths are 0x10 for non-null instances and 0x00 for NULL instances."
- Applies to 7.1 client: both
- Test idea: GUID column `24 10`. Value `10` + 16 bytes is non-null, `00` is NULL. Any other length is rejected.
- Disposition: test

### DT-014
- Section: 2.2.5.4.3 (line 2242)
- Quote: "For BITNTYPE, the only valid lengths are 0x01 for non-null instances and 0x00 for NULL instances."
- Applies to 7.1 client: both
- Test idea: BITN `68 01`. Value `01 01` is true, `00` is NULL.
- Disposition: test

### DT-015
- Section: 2.2.5.4.3 (lines 2244-2259)
- Quote: "For DATENTYPE, the only valid lengths are 0x03 ... For TIMENTYPE ... For DATETIME2NTYPE ... For DATETIMEOFFSETNTYPE ..."
- Applies to 7.1 client: not-7.1 (introduced in TDS 7.3)
- Test idea: none.
- Disposition: n/a: not in TDS 7.1 (introduced in 7.3)

### DT-016
- Section: 2.2.5.4.3 (lines 2261-2262)
- Quote: "Exceptions are thrown when invalid lengths are presented to the server during BulkLoadBCP and RPC requests."
- Applies to 7.1 client: emit (the client must only send valid lengths. If it doesn't, the server returns an error.)
- Test idea: property test that every RPC param the client encodes uses only valid lengths.
- Disposition: test

### DT-017
- Section: 2.2.5.4.3 (line 2264)
- Quote: "For all variable length data types, the value is 0x00 for NULL instances."
- Applies to 7.1 client: both. Applies to the BYTELEN_TYPE group. For the legacy BYTELEN char/binary types (0x2F/0x27/0x2D/0x25) NULL and empty are therefore indistinguishable. USHORTLEN and LONGLEN types use CHARBIN_NULL instead (STR-006, DT-024, DT-025).
- Test idea: a legacy VARCHARTYPE (0x27) value with length 0 is reported as NULL (or empty, but documented).
- Disposition: test

### DT-018
- Section: 2.2.5.4.3 (lines 2266-2286)
- Quote: "USHORTLEN_TYPE = BIGVARBINARYTYPE / BIGVARCHARTYPE / BIGBINARYTYPE / BIGCHARTYPE / NVARCHARTYPE / NCHARTYPE ; the length value associated with these data types is specified within a USHORT"
- Applies to 7.1 client: both
- Test idea: see STR-004.
- Disposition: test

### DT-019
- Section: 2.2.5.4.3 (lines 2288-2304)
- Quote: "LONGLEN_TYPE = IMAGETYPE / NTEXTTYPE / SSVARIANTTYPE / TEXTTYPE / XMLTYPE ; the length value associated with these data types is specified within a LONG ... XMLTYPE is only a valid LONGLEN_TYPE for BulkLoadBCP."
- Applies to 7.1 client: both (XML part not-7.1)
- Test idea: see STR-004.
- Disposition: test

### DT-020
- Section: 2.2.5.4.3 (lines 2301-2306)
- Quote: "MaxLength for an SSVARIANTTYPE is 8009 (8000 for strings)."
- Applies to 7.1 client: parse (see the DT-007 ambiguity)
- Test idea: COLMETADATA `62 49 1F 00 00` gives maxlen 8009.
- Disposition: test

### DT-021
- Section: 2.2.5.4.3 (lines 2314-2316)
- Quote: "Nullable values are returned by using the INTNTYPE, BITNTYPE, FLTNTYPE, GUIDTYPE, MONEYNTYPE, and DATETIMNTYPE tokens which will use the length byte to specify the length of the value or GEN_NULL as appropriate."
- Applies to 7.1 client: parse
- Test idea: a nullable int column arrives as `26 04`, and its ROW values as `04 xx xx xx xx` or `00`.
- Disposition: test

### DT-022
- Section: 2.2.5.4.4 (lines 2354-2362)
- Quote: "The regular type with a known maximum size range defined by USHORTLEN_TYPE. For BIGVARCHARTYPE and BIGVARBINARYTYPE, the range is 0 to 8000. For NVARCHARTYPE, the range is 0 to 4000." / "... max size of 0xFFFF, defined by PARTLENTYPE. This class of types was introduced in TDS 7.2." / 2.2.5.1: "USHORTCHARBINLEN: ... The range is 0 to 8000."
- Applies to 7.1 client: both for the regular range. MAX types are not-7.1. AMBIGUOUS: "0 to 4000" for NVARCHAR is in characters. The on-wire USHORT max length is in bytes (up to 8000 = 0x1F40) for NCHAR/NVARCHAR. Values longer than 8000 bytes must be sent as text/ntext/image in 7.1.
- Test idea: an RPC NVARCHAR parameter of 5000 characters cannot use 0xE7. The client must switch to NTEXT (0x63) or fail. Check that it never emits maxlen 0xFFFF.
- Disposition: test

### DT-023
- Section: 2.2.5.4.3 (lines 2322-2325)
- Quote: "A program that MUST pad a value to a fixed length typically adds blanks to the end of a char and adds binary zeros to the end of a binary."
- Applies to 7.1 client: parse (informational: char(n) values arrive space-padded)
- Test idea: a char(5) column with "ab" arrives as `05 00 61 62 20 20 20` (BIGCHAR). The client returns it as is, padding included.
- Disposition: test

### DT-024
- Section: 2.2.5.4.3 (lines 2318-2322)
- Quote: "Char and binary data types have values that either are null or are 0 to 65534 (0x0000 to 0xFFFE) bytes of data. Null is represented by a length of 65535 (0xFFFF). A non-nullable char or binary can still have a length of zero (for example, an empty value)."
- Applies to 7.1 client: parse. (The 65534 upper bound contradicts the 0 to 8000 range of USHORTCHARBINLEN in 2.2.5.1; without PLP, as in 7.1, 8000 is the effective limit.)
- Test idea: a USHORTLEN value of length 0 is an empty string, 0xFFFF is NULL.
- Disposition: test

### DT-025
- Section: 2.2.5.4.3 (lines 2324-2326)
- Quote: "Text and image data types have values that either are null or are 0 to 2 gigabytes (0x00000000 to 0x7FFFFFFF bytes) of data. Null is represented by a length of -1 (0xFFFFFFFF). No other length specification is supported."
- Applies to 7.1 client: parse. In ROW, a NULL text/ntext/image value is a zero-length TextPointer with nothing after it (2.2.7.20), so the -1 form belongs to RPC parameters rather than result rows. tdslite does not range-check the length (DEV-TEXT-LENGTH): it waits for 2 GB and reports a lost connection.
- Test idea: an image value whose length is 0x80000000 is rejected as malformed (response error), not waited for.
- Disposition: test

## 2.2.5.5.1-3 Value encodings

### VAL-001
- Section: 2.2.5.5.1.1 (lines 2375-2382)
- Quote: "All integer types are represented in reverse byte order (little-endian) unless otherwise specified. Each integer takes a whole number of bytes as follows: bit: 1 byte  tinyint: 1 byte  smallint: 2 bytes  int: 4 bytes  bigint: 8 bytes"
- Applies to 7.1 client: both
- Test idea: smallint -2 is `FE FF`, bigint 1 is `01 00 00 00 00 00 00 00`. tinyint is unsigned (0-255). bit: any nonzero is true (tolerance).
- Disposition: test

### VAL-002
- Section: 2.2.5.5.1.2 (lines 2386-2387)
- Quote: "timestamp/rowversion is represented as an 8-byte binary sequence with no particular interpretation."
- Applies to 7.1 client: parse (timestamp columns come as BIGBINARY(8) 0xAD maxlen 8, with UserType 0x0050 in COLMETADATA; that UserType detail is outside this range)
- Test idea: the client returns 8 raw bytes and does not byte-swap them.
- Disposition: test

### VAL-003
- Section: 2.2.5.5.1.4 (lines 2396-2397)
- Quote: "smallmoney is represented as a 4-byte signed integer. The TDS value is the smallmoney value multiplied by 104." [extraction lost the superscript: 10^4]
- Applies to 7.1 client: both
- Test idea: smallmoney 1.2345 is int32 12345 = `39 30 00 00`. -1.0000 is `F0 D8 FF FF`.
- Disposition: test

### VAL-004
- Section: 2.2.5.5.1.4 (lines 2405-2408)
- Quote: "money is represented as an 8-byte signed integer. The TDS value is the money value multiplied by 104. The 8-byte signed integer itself is represented in the following sequence: One 4-byte integer that represents the more significant half. One 4-byte integer that represents the less significant half."
- Applies to 7.1 client: both
- Test idea: money 1.0000 is int64 10000 = 0x0000000000002710. The wire bytes are high-half first `00 00 00 00`, then low-half `10 27 00 00`. A naive LE int64 read would give 10000<<32. Also test a negative value: -1.0000 is 0xFFFFFFFFFFFFD8F0, so the wire is `FF FF FF FF F0 D8 FF FF`.
- Disposition: test

### VAL-005
- Section: 2.2.5.5.1.5 (lines 2411-2412)
- Quote: "float(n) follows the 32-bit [IEEE754] binary specification when n <= 24 and the 64-bit [IEEE754] binary specification when 25 <= n <= 53."
- Applies to 7.1 client: both (little-endian byte order per GRM-001)
- Test idea: real 1.5 is `00 00 C0 3F`, float 1.5 is `00 00 00 00 00 00 F8 3F`. Also check NaN/Inf passthrough (tolerance).
- Disposition: test

### VAL-006
- Section: 2.2.5.5.1.6 (lines 2415-2428)
- Quote: "One 1-byte unsigned integer that represents the sign of the decimal value as follows: 0 means negative. 1 means nonnegative. One 4-, 8-, 12-, or 16-byte signed integer that represents the decimal value multiplied by 10s. The maximum size of this integer is determined based on p as follows: 4 bytes if 1 <= p <= 9. 8 bytes if 10 <= p <= 19. 12 bytes if 20 <= p <= 28. 16 bytes if 29 <= p <= 38. The actual size of this integer could be less than the maximum size, depending on the value. In all cases, the integer part MUST be 4, 8, 12, or 16 bytes." ["10s" = 10^s]
- Applies to 7.1 client: both (emit: tdslite does not send decimal parameters). The spec calls the integer "signed", but with a separate sign byte it is a little-endian magnitude. tdslite delivers the raw bytes; its sql_decimal decodes only precision 1-18 (DEV-DECIMAL-PRECISION) and only the maximum magnitude width (DEV-DECIMAL-WIDTH).
- Test idea: decimal(5,2) -123.45 is `05 00 39 30 00 00`. decimal(38,0) value 1 sent with length 0x05 must decode correctly, as must the same value with length 0x11. Negative zero (sign 0, magnitude 0) decodes as 0.
- Disposition: test

### VAL-007
- Section: 2.2.5.5.1.7 (line 2431)
- Quote: "uniqueidentifier is represented as a 16-byte binary sequence with no specific interpretation."
- Applies to 7.1 client: both. NOTE: the spec gives no byte order. In practice SQL Server uses the Windows GUID layout (Data1 LE32, Data2 LE16, Data3 LE16, Data4 8 bytes as is). The client must not reinterpret the bytes if it exposes them raw.
- Test idea: the server sends `33 22 11 00 55 44 77 66 88 99 AA BB CC DD EE FF`. If the client formats a string, it must be 00112233-4455-6677-8899-AABBCCDDEEFF.
- Disposition: test

### VAL-008
- Section: 2.2.5.5.1.8 (lines 2434-2436)
- Quote: "smalldatetime is represented in the following sequence: One 2-byte unsigned integer that represents the number of days since January 1, 1900. One 2-byte unsigned integer that represents the number of minutes elapsed since 12 AM that day."
- Applies to 7.1 client: both
- Test idea: 1900-01-02 00:01 is `01 00 01 00`. 2079-06-06 23:59 is `FF FF 9F 05`. Days come first, then minutes.
- Disposition: test

### VAL-009
- Section: 2.2.5.5.1.8 (lines 2437-2443)
- Quote: "datetime is represented in the following sequence: One 4-byte signed integer that represents the number of days since January 1, 1900. Negative numbers are allowed to represent dates since January 1, 1753. One 4-byte unsigned integer that represents the number of one three-hundredths of a second (300 counts per second) elapsed since 12 AM that day."
- Applies to 7.1 client: both
- Test idea: 1753-01-01 00:00 is days -53690 = `46 2E FF FF`, ticks `00 00 00 00`. 1900-01-01 00:00:01 is `00 00 00 00 2C 01 00 00`. 23:59:59.997 is ticks 25919999 = `FF 81 8B 01`.
- Disposition: test

### VAL-010
- Section: 2.2.5.5.1.8 (lines 2444-2466)
- Quote: "date is represented as one 3-byte unsigned integer ... time(n) ... datetime2(n) ... datetimeoffset(n) ... The time zone offset MUST be between -840 and 840."
- Applies to 7.1 client: not-7.1 (the date/time types are introduced in TDS 7.3 per DT-006)
- Test idea: none.
- Disposition: n/a: not in TDS 7.1 (introduced in 7.3)

### VAL-011
- Section: 2.2.5.5.2 (lines 2470-2504)
- Quote: "The following data type definition stream is used for UDT_INFO in TYPE_INFO. This data type was introduced in TDS 7.2."
- Applies to 7.1 client: not-7.1
- Test idea: none.
- Disposition: n/a: not in TDS 7.1 (introduced in 7.2)

### VAL-012
- Section: 2.2.5.5.3 (line 2508)
- Quote: "This section defines the XML data type definition stream, which was introduced in TDS 7.2."
- Applies to 7.1 client: not-7.1
- Test idea: none.
- Disposition: n/a: not in TDS 7.1 (introduced in 7.2)

## 2.2.5.5.4 sql_variant

### VAR-001
- Section: 2.2.5.5.4 (lines 2545-2564)
- Quote: "for those that are not NULL (GEN_NULL) the SSVARIANTTYPE instance has an SSVARIANT_INSTANCE internal structure ... VARIANT_BASETYPE = BYTE ; data type definition  VARIANT_PROPBYTES = BYTE ; see below  VARIANT_PROPERTIES = *BYTE ; see below  VARIANT_DATAVAL = 1*BYTE ; actual data value ... VARIANT_BASETYPE is the TDS token of the base type."
- Applies to 7.1 client: parse (see DT-007). The outer value is LONGLEN-prefixed; "GEN_NULL" for a NULL sql_variant conflicts with the LONGLEN length. Resolved: a NULL sql_variant is a LONGLEN of 0 (what SQL Server sends); the harness uses that.
- Test idea: ROW sql_variant `06 00 00 00 | 38 | 00 | 2A 00 00 00` gives int 42. `00 00 00 00` gives NULL.
- Disposition: test

### VAR-002
- Section: 2.2.5.5.4 (lines 2566-2581). The table is garbled; reconstructed from the surrounding text.
- Quote: (table) "GUIDTYPE, BITTYPE, INT1TYPE, INT2TYPE, INT4TYPE, INT8TYPE, DATETIMETYPE, DATETIM4TYPE, FLT4TYPE, FLT8TYPE, MONEYTYPE, MONEY4TYPE, DATENTYPE: 0 <not specified>; TIMENTYPE, DATETIME2NTYPE, DATETIMEOFFSETNTYPE: 1, 1 byte specifying scale; BIGVARBINARYTYPE, BIGBINARYTYPE: 2, 2 bytes specifying max length; NUMERICNTYPE, DECIMALNTYPE: 2, 1 byte for precision followed by 1 byte for scale; BIGVARCHARTYPE, BIGCHARTYPE, NVARCHARTYPE, NCHARTYPE: 7, 5-byte COLLATION, followed by a 2-byte max length" (reconstructed)
- Applies to 7.1 client: parse
- Test idea: variant nvarchar "hi" is `0D 00 00 00 E7 07 09 04 D0 00 34 40 1F 68 00 69 00` (total 13 = 1+1+7+4). The DATAVAL length = outer length - 2 - propbytes.
- Disposition: test

### VAR-003
- Section: 2.2.5.5.4 (lines 2583-2585; note <15>)
- Quote: "Data types cannot be NULL when inside a sql_variant. ... A raw collation SHOULD NOT be specified within a sql_variant." / <15>: "Microsoft implementations return an error if a client does send a raw collation within a sql_variant."
- Applies to 7.1 client: emit only (both rules constrain the sender of a sql_variant value). tdslite does not send sql_variant parameters.
- Test idea: if the client sends sql_variant params, the inner collation is non-zero.
- Disposition: n/a: optional feature tdslite does not implement: sql_variant parameters (both rules constrain the sender of a variant)

## 2.2.5.6 TYPE_INFO

### TI-001
- Section: 2.2.5.6 (lines 2933-2936)
- Quote: "For columns of fixed data length, the type is all that is required to determine the data length. For columns of a variable-length type, TYPE_VARLEN defines the length of the data contained within the column"
- Applies to 7.1 client: both
- Test idea: TYPE_INFO for INT4 is `38`. For INTN it is `26 04`. In TYPE_INFO, TYPE_VARLEN is the column's max length. The per-row actual length appears again in ROW.
- Disposition: test

### TI-002
- Section: 2.2.5.6 (lines 2936-2941, 2946-2947, 2973-2977)
- Quote: "with the following exceptions introduced in TDS 7.3: DATE MUST NOT have a TYPE_VARLEN. ... TIMENTYPE, DATETIME2NTYPE, and DATETIMEOFFSETNTYPE MUST NOT have a TYPE_VARLEN." / "(VARLENTYPE SCALE) ; (introduced in TDS 7.3)  VARLENTYPE ; (introduced in TDS 7.3)"
- Applies to 7.1 client: not-7.1
- Test idea: none.
- Disposition: n/a: not in TDS 7.1 (introduced in 7.3)

### TI-003
- Section: 2.2.5.6 (lines 2943-2948)
- Quote: "PRECISION and SCALE MUST occur if the type is NUMERICTYPE, NUMERICNTYPE, DECIMALTYPE, or DECIMALNTYPE. ... PRECISION MUST be less than or equal to decimal 38 and SCALE MUST be less than or equal to the precision value."
- Applies to 7.1 client: parse: PRECISION and SCALE are read from TYPE_INFO and give the value its scale. The <= 38 and <= precision limits constrain the sender. Emit: tdslite does not send decimal/numeric parameters (they are refused before sending).
- Test idea: emit: RPC decimal param TYPE_INFO `6A 11 26 04` (maxlen 17, p 38, s 4). Parse: COLMETADATA with p=39 or s>p must be rejected.
- Disposition: test

### TI-004
- Section: 2.2.5.6 (lines 2950-2951)
- Quote: "COLLATION occurs only if the type is BIGCHARTYPE, BIGVARCHARTYPE, TEXTTYPE, NTEXTTYPE, NCHARTYPE, or NVARCHARTYPE."
- Applies to 7.1 client: both. KEY: legacy CHARTYPE 0x2F and VARCHARTYPE 0x27 have NO collation. IMAGE, BIGBINARY and BIGVARBINARY have none either. Collation in TYPE_INFO is a 7.1 feature: SQL 2000 introduced per-column collation. TDS 7.0 has no COLLATION. This range does not say so explicitly (see the LOGIN7/COLMETADATA catalogs).
- Test idea: COLMETADATA BIGVARCHAR is `A7 32 00 09 04 D0 00 34`, consumed as 8 bytes. A legacy VARCHAR (0x27) column is `27 32`, 2 bytes with no collation. The client must consume exactly these.
- Disposition: test

### TI-005
- Section: 2.2.5.6 (lines 2959-2993)
- Quote: "TYPE_INFO = FIXEDLENTYPE / (VARLENTYPE TYPE_VARLEN [COLLATION]) / (VARLENTYPE TYPE_VARLEN [PRECISION SCALE]) / (VARLENTYPE SCALE) ; (introduced in TDS 7.3) / VARLENTYPE ; (introduced in TDS 7.3) / (PARTLENTYPE [USHORTMAXLEN] [COLLATION] [XML_INFO] [UDT_INFO])"
- Applies to 7.1 client: both. Only the first three alternatives exist in 7.1.
- Test idea: the client's TYPE_INFO parser, given each of the first three forms, consumes the exact length. The PARTLENTYPE form (USHORTMAXLEN 0xFFFF) must not occur in 7.1.
- Disposition: test

### TI-006
- Section: 2.2.5.6 (lines 2953-2957)
- Quote: "UDT_INFO always occurs if the type is UDTTYPE. XML_INFO always occurs if the type is XMLTYPE. USHORTMAXLEN does not occur if PARTLENTYPE is XMLTYPE or UDTTYPE."
- Applies to 7.1 client: not-7.1
- Test idea: none.
- Disposition: n/a: not in TDS 7.1 (introduced in 7.2)

### TI-007 (cross-reference, outside range)
- Section: 2.2.7.4 COLMETADATA (lines 5017-5021, 5307-5312), 2.2.7.20 ROW (lines 7166-7178)
- Quote: "NumParts = BYTE ; (introduced in TDS 7.2) ... TableName = US_VARCHAR ; (removed in TDS 7.2)" (line 5017-5021, ALTMETADATA) and "TextPointer and Timestamp MUST NOT be specified if the instance of type text/ntext/image is a NULL instance" (line 7178)
- Applies to 7.1 client: parse. In 7.1 a TEXT/NTEXT/IMAGE column in COLMETADATA is followed by TableName as a single US_VARCHAR. In 7.2+ it is NumParts + PartName list. This sits beside TYPE_INFO, so it matters when walking TYPE_INFO.
- Test idea: the fake server sends a COLMETADATA text column `23 FF FF FF 7F 09 04 D0 00 34 03 00 74 00 62 00 6C 00` then ColName. The client consumes the 7.1 single-US_VARCHAR table name.
- Disposition: test
