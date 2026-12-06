# Requirements: tokens

Extracted from [MS-TDS] rev 33.0 (`extras/docs/ms-tds-r33.0.pdf`). Each entry ends with a
`Disposition` line, checked by `tools/coverage.py`:

- `test`: one or more tests cite this ID in `TDS_SPEC` (deviations included).
- `n/a: <reason>`: does not bind tdslite as a TDS 7.1 client (not in 7.1, server-only,
  feature tdslite does not implement). Say which.
- `untestable: <reason>`: binds the client but cannot be observed through the harness.

Section scope: 2.2.4 (token streams and token classes), 2.2.5.8 (token list) and 2.2.7.x, except
LOGINACK (login area) and ALTMETADATA/ALTROW/RETURNVALUE (sequencing area). Tests: `c06*.cpp`.
Entries marked "added in review" were not in the machine-assisted catalog; they came from re-reading
those sections.

Appendix A product-behaviour notes on these sections:

| Note | Line | Section | Content (verbatim, abridged) | 7.1 relevance |
|---|---|---|---|---|
| <8> | 13792 | 2.2.4.3 | "Not all pre-SQL Server 7.0 servers support the attention signal by using the message header. The older implementation was for the client to send a 1-byte message (no header) containing "A" by using the out-of-band write." | none (pre-7.0) |
| <38> | 13949 | 2.2.7.1 | "ALTMETADATA_TOKEN is supported only by SQL Server 7.0, SQL Server 2000, SQL Server 2005, SQL Server 2008, and SQL Server 2008 R2." | a 7.1 server (SQL 2000) can send it |
| <39> | 13952 | 2.2.7.2 | ALTROW_TOKEN: the same list | same |
| <40> | 13955 | 2.2.7.4 | fHidden is supported only via a many-to-many result and ODBC, on newer servers | n/a |
| <41> | 13960 | 2.2.7.4 | "The NoMetaData parameter is supported only by SQL Server 7.0, SQL Server 2000, SQL Server 2005, SQL Server 2008, SQL Server 2008 R2, SQL Server 2012, and SQL Server 2014." | only if fNoMetaData is used |
| <42> | 13964 | 2.2.7.5 | DATACLASSIFICATION is not supported by SQL Server 7.0–2017 | n/a |
| <43>/<45>/<46> | 13968/14001/14004 | 2.2.7.6/7/8 | "The 0x4: DONE_INXACT bit is not set by SQL Server and is reserved for future use." | ignore bit 0x4 |
| <44> | 13971 | 2.2.7.6 | "If the client TDS level is 7.0 or 7.1, DoneRowCount is always LONG." (see SEQ-007) | **key** |
| <47> | 14007 | 2.2.7.9 | "Type 16: Transaction Manager Address is not used by SQL Server." | n/a |
| <48>/<62> | 14009/14066 | 2.2.7.10/13 | "Numbers less than 20001 are reserved by SQL Server." | informational |
| <49> | 14011 | 2.2.7.10 | "SQL Server does not raise system errors with severities of 0 through 9." | informational |
| <50> | 14013 | 2.2.7.10 | "For compatibility reasons, SQL Server converts severity 10 to severity 0 before returning the error information to the calling application." | INFO Class 0 is normal |
| <51>–<60> | 14016–14063 | 2.2.7.11 | FeatureExt-specific product support | n/a (7.4) |
| <61> | 14064 | 2.2.7.12 | "The FEDAUTHINFO token is not supported by SQL Server." | n/a |
| <63> | 14068 | 2.2.7.14 | TDSVersion network-format table (TOK-LACK-004) | **key** |

### TOK-001
- Section: 2.2.4 (lines 1439-1458)
- Quote: table "Token stream?": Pre-Login Client No; Login Client No; SQL Command Client No; Bulk Load Client Yes; RPC Client Yes; Attention Client No; Transaction Manager Request Client No; Pre-Login Response Server No; Login Response Server Yes; Row Data/Return Status/Return Parameters/Response Completion/Error and Info Server Yes; Attention Acknowledgement Server No.
- Applies to 7.1 client: both
- Test idea: SQL batch payload starts directly with UTF-16 text (no token byte). The PRELOGIN response is parsed as an option table. Everything else from the server is parsed as tokens. (The table says "Attention Acknowledgement ... No", but the ack is actually a DONE token inside a token-stream response. The client should parse it as a token stream.)
- Disposition: test

### TOK-002
- Section: 2.2.4.1 (lines 1468-1471)
- Quote: "In these cases, all the information required to describe the packet data is contained in the packet header. This is referred to as a tokenless stream and is essentially just a collection of packets and data."
- Applies to 7.1 client: both
- Test idea: the SQL batch text length is derived only from the packet Length fields, with no length prefix (and no ALL_HEADERS in 7.1).
- Disposition: test

### TOK-003
- Section: 2.2.4.2.1 (lines 1481-1485)
- Quote: "There are four classes of token definitions: Zero Length Token(xx01xxxx) Fixed Length Token(xx11xxxx) Variable Length Tokens(xx10xxxx) Variable Count Tokens(xx00xxxx)"
- Applies to 7.1 client: parse
- Test idea: bit numbering is MSB-first (bit 0 = 0x80). This checks out against real tokens: RETURNSTATUS 0x79 = 0111 1001 is fixed with 4 bytes, and DONE 0xFD is fixed with 8 bytes in 7.1. A generic skipper can use the class. The fake server injects an unknown fixed-length token (for example 0x3C followed by 4 bytes, a hypothetical value). The test checks whether the client skips it by class or fails cleanly.
- Disposition: test

### TOK-004
- Section: 2.2.4.2.1.1 (lines 1491-1492)
- Quote: "This class of token is not followed by a length specification. There is no data associated with the token."
- Applies to 7.1 client: parse. NOTE: ROW 0xD1 (1101 0001) and ALTROW 0xD3 fall into this bit class, yet they are followed by row data whose size comes from COLMETADATA/ALTMETADATA. The "no data" statement does not hold for them.
- Test idea: the client must parse ROW using metadata, not treat it as zero-length.
- Disposition: test

### TOK-005
- Section: 2.2.4.2.1.2 (lines 1502-1516)
- Quote: "This class of token is followed by 1, 2, 4, or 8 bytes of data. No length specification follows this token because the length of its associated data is encoded in the token itself." Bits 4-5: 00 = 1 byte, 01 = 2 bytes, 10 = 4 bytes, 11 = 8 bytes (bits 2-3 = 11).
- Applies to 7.1 client: parse
- Test idea: DONE/DONEPROC/DONEINPROC (0xFD/0xFE/0xFF) are exactly 8 data bytes in 7.1 (Status USHORT, CurCmd USHORT, DoneRowCount LONG). RETURNSTATUS 0x79 has 4. OFFSET 0x78 has 4. Feed a 7.2-style 12-byte DONE to the 7.1 client: it must not silently misparse. Expect a desync or error, which documents the behavior.
- Disposition: test

### TOK-006
- Section: 2.2.4.2.1.2 (lines 1524-1527)
- Quote: "Fixed-length tokens are used by the following data types: bigint, int, smallint, tinyint, float, real, money, smallmoney, datetime, smalldatetime, and bit. The type definition is always represented in COLMETADATA (section 2.2.7.4) and ALTMETADATA (section 2.2.7.1) data streams as a single byte Type."
- Applies to 7.1 client: parse
- Test idea: COLMETADATA with an INT4TYPE column has TYPE_INFO = the single byte 0x38, with no length byte.
- Disposition: test

### TOK-007
- Section: 2.2.4.2.1.3 (lines 1531-1533)
- Quote: "Except as noted later in this section, this class of token definition is followed by a length specification. The length, in bytes, of this length is included in the token itself as a Length value (see section 2.2.7.3)."
- Applies to 7.1 client: parse. NOTE: this range does not state the width of the length field. In 7.1 every xx10xxxx token (ENVCHANGE 0xE3, ERROR 0xAA, INFO 0xAB, LOGINACK 0xAD, RETURNVALUE 0xAC, ORDER 0xA9, COLINFO 0xA5, TABNAME 0xA4, SSPI 0xED) uses a USHORT length per section 2.2.7.x (outside this range).
- Test idea: the fake server sends an ENVCHANGE with an unknown type (for example 0x63) inside a valid USHORT-length envelope. The client must skip it by length and keep parsing.
- Disposition: test

### TOK-008
- Section: 2.2.4.2.1.3 (lines 1537-1544)
- Quote: "Char and binary data types have values that are either null or 0 to 65534 (0x0000 to 0xFFFE) bytes in length. Null is represented by a length of 65535 (0xFFFF). A char or binary, which cannot be null, can still have a length of zero (for example an empty value)."
- Applies to 7.1 client: both (applies to USHORTLEN types BIGCHAR/BIGVARCHAR/BIGBINARY/BIGVARBINARY/NCHAR/NVARCHAR)
- Test idea: ROW with an NVARCHAR value length `FF FF` must decode as NULL. Length `00 00` must decode as the empty string, not NULL.
- Disposition: test

### TOK-009
- Section: 2.2.4.2.1.3 (lines 1546-1548)
- Quote: "Text and image data types have values that are either null, or 0 to 2 gigabytes (0x00000000 to 0x7FFFFFFF bytes) in length. Null is represented by a length of -1 (0xFFFFFFFF). No other length specification is supported."
- Applies to 7.1 client: both. NOTE: in ROW tokens a NULL text/ntext/image actually appears as TextPointer length 0x00 with no timestamp or data (2.2.7.20, outside this range). See the TEXT layout section.
- Test idea: RPC parameter text NULL: the client emits a 4-byte length `FF FF FF FF`. ROW text value with an 0x80000000-or-larger length: the client must reject it rather than allocate.
- Disposition: test

### TOK-010
- Section: 2.2.4.2.1.3 (line 1550)
- Quote: "Other nullable data types have a length of 0 if they are null."
- Applies to 7.1 client: both
- Test idea: INTN column with BYTELEN 0x00 decodes as NULL. Emit INTN NULL parameter as `26 04 00` (type, maxlen, len=0).
- Disposition: test

### TOK-011
- Section: 2.2.4.2.1.3 (lines 1552-1553)
- Quote: "Note The DATACLASSIFICATION variable length token does not start with a length specification"
- Applies to 7.1 client: not-7.1 (DATACLASSIFICATION 0xA3 introduced in TDS 7.4)
- Test idea: none. Optionally check that 0xA3 is reported as an unknown token.
- Disposition: n/a: not in TDS 7.1 (introduced in TDS 7.4: DATACLASSIFICATION)

### TOK-012
- Section: 2.2.4.2.1.4 (lines 1557-1568)
- Quote: "This class of token definition is followed by a count of the number of fields that follow the token. ... The total length of the token can be determined only by walking the fields. ... Currently there are two variable count tokens. COLMETADATA (section 2.2.7.4) and ALTMETADATA (section 2.2.7.1) both use a 2-byte count."
- Applies to 7.1 client: parse
- Test idea: COLMETADATA `81 03 00 ...` is 3 columns (LE USHORT). Count 0xFFFF (the NoMetaData marker per 2.2.7.4, supported by SQL 2000 per <41>) must be handled as "no metadata" or rejected, not looped 65535 times.
- Disposition: test

### TOK-013
- Section: 2.2.4.3 (lines 1572-1574)
- Quote: "The DONE token (section 2.2.7.6) marks the end of the response for each executed SQL statement. Based on the SQL statement and the context in which it is executed, the server MAY generate a DONEPROC (section 2.2.7.8) or DONEINPROC (section 2.2.7.7) token instead."
- Applies to 7.1 client: parse
- Test idea: a batch response that ends with DONEPROC (not DONE) and DONE_MORE clear must still complete the request.
- Disposition: test

### TOK-014
- Section: 2.2.4.3 (lines 1576-1580; note <8>)
- Quote: "If that function is not supported, the client MUST simply read and discard all of the data, except SESSIONSTATE data (section 2.2.7.21), from the server until the final DONE token, which acknowledges that the attention signal is read." / <8>: "The older implementation was for the client to send a 1-byte message (no header) containing "A" by using the out-of-band write."
- Applies to 7.1 client: parse, but only after the client has sent an Attention. The SESSIONSTATE exception is not-7.1 (0xE4 is 7.4). The 1-byte "A" attention (<8>) is pre-7.0 only, so a 7.1 client sends the 8-byte type-6 header.
- Test idea: after cancel, the fake server sends ROW, ROW, DONE(0x0001 MORE), DONE(0x0020 ATTN). The client discards everything up to and including the ATTN DONE.
- Disposition: test
### TKL-001
- Section: 2.2.5.8 (lines 3051-3097). The table is garbled; see the layout section.
- Quote: "ALTMETADATA_TOKEN = %x88  ALTROW_TOKEN = %xD3  COLMETADATA_TOKEN = %x81  COLINFO_TOKEN = %xA5  DATACLASSIFICATION_TOKEN = %xA3 (introduced in TDS 7.4)  DONE_TOKEN = %xFD  DONEPROC_TOKEN = %xFE  DONEINPROC_TOKEN = %xFF  ENVCHANGE_TOKEN = %xE3  ERROR_TOKEN = %xAA  FEATUREEXTACK_TOKEN = %xAE (introduced in TDS 7.4)  FEDAUTHINFO_TOKEN = %xEE (introduced in TDS 7.4)  INFO_TOKEN = %xAB  LOGINACK_TOKEN = %xAD  NBCROW_TOKEN = %xD2 (introduced in TDS 7.3)  OFFSET_TOKEN = %x78  ORDER_TOKEN = %xA9  RETURNSTATUS_TOKEN = %x79  RETURNVALUE_TOKEN = %xAC  ROW_TOKEN = %xD1  SESSIONSTATE_TOKEN = %xE4 (introduced in TDS 7.4)  SSPI_TOKEN = %xED  TABNAME_TOKEN = %xA4  TVP_ROW_TOKEN = %x01" (reconstructed)
- Applies to 7.1 client: parse (the 7.1 set: 0x88, 0xD3, 0x81, 0xA5, 0xFD, 0xFE, 0xFF, 0xE3, 0xAA, 0xAB, 0xAD, 0x78, 0xA9, 0x79, 0xAC, 0xD1, 0xED, 0xA4)
- Test idea: a response containing each 7.1 token. The client parses or skips each one without desync. A 0xD2 NBCROW in a 7.1 session is a protocol error.
- Disposition: test

### TKL-002
- Section: 2.2.5.8 + 2.2.7.16 (line 6863, outside range) + <38>/<39>
- Quote: "The token was removed in TDS 7.2." (OFFSET) / "<38> ALTMETADATA_TOKEN is supported only by SQL Server 7.0, SQL Server 2000, SQL Server 2005, SQL Server 2008, and SQL Server 2008 R2." / "<39> ALTROW_TOKEN is supported only by SQL Server 7.0, SQL Server 2000, ..."
- Applies to 7.1 client: parse. OFFSET (0x78, fixed 4 bytes) exists in 7.1 only. COMPUTE results (ALTMETADATA 0x88 / ALTROW 0xD3) can come from a SQL 2000 server.
- Test idea: the fake server sends `78 01 00 05 00` (OFFSET) between tokens. The client skips 4 bytes. `SELECT ... COMPUTE SUM(x)` gives an ALTMETADATA + ALTROW sequence that the client parses or skips without desync.
- Disposition: test

### GEN-001
- Section: 2.2.4.2 (line 1475)
- Quote: "a token stream consists of a single byte identifier, followed by token-specific data."
- Applies to 7.1 client: parse
- Test idea: The fake server sends a table response (packet type 0x04) made of tokens back to back with no padding. The client must consume every byte and stop exactly at EOM.
- Disposition: test

### GEN-002
- Section: 2.2.4.2.1 (line 1480)
- Quote: "There are four classes of token definitions:  Zero Length Token(xx01xxxx)  Fixed Length Token(xx11xxxx)  Variable Length Tokens(xx10xxxx)  Variable Count Tokens(xx00xxxx)"
- Applies to 7.1 client: parse (bit positions are written MSB-first: "xx" are bits 7–6, and the class is bits 5–4)
- Test idea: Unit-test a token-class helper. 0xD1→zero-length, 0x79/0xFD→fixed, 0xE3/0xAA→variable-length, 0x81/0x88→variable-count.
- Disposition: test

### GEN-003
- Section: 2.2.4.2.1.2 (line 1502)
- Quote: "This class of token is followed by 1, 2, 4, or 8 bytes of data. No length specification follows this token because the length of its associated data is encoded in the token itself." Table: bits 4–5 (MSB-first positions) `00`→1 byte, `01`→2, `10`→4, `11`→8.
- Applies to 7.1 client: parse
- Test idea: 0x79 (0111 1001) means 4 data bytes. 0xFD/0xFE/0xFF (..11 11..) mean **8** data bytes. That equals 7.1 DONE (2+2+4). In 7.2+ DONE is 12 bytes, so the class rule only holds at ≤7.1. Feed a 7.1 DONE and check that exactly 8 bytes follow the token byte.
- Disposition: test

### GEN-004
- Section: 2.2.4.2.1.3 (line 1529)
- Quote: "Except as noted later in this section, this class of token definition is followed by a length specification." ... "Note The DATACLASSIFICATION variable length token does not start with a length specification (see section 2.2.7.5)."
- Applies to 7.1 client: parse. Observation, not stated by the spec: RETURNVALUE (0xAC) and FEATUREEXTACK (0xAE) are also in the xx10 class and have **no** length field. A generic "skip by USHORT length" routine must exclude 0xAC.
- Test idea: Send RETURNVALUE. The client must not read the 2 bytes after 0xAC as a length; they are ParamOrdinal.
- Disposition: test

### GEN-005
- Section: 2.2.4.2.1.3 (line 1537)
- Quote: "Char and binary data types have values that are either null or 0 to 65534 (0x0000 to 0xFFFE) bytes in length. Null is represented by a length of 65535 (0xFFFF)." / "Text and image data types have values that are either null, or 0 to 2 gigabytes (0x00000000 to 0x7FFFFFFF bytes) in length. Null is represented by a length of -1 (0xFFFFFFFF)." / "Other nullable data types have a length of 0 if they are null."
- Applies to 7.1 client: parse (ROW / RETURNVALUE value encoding)
- Test idea: A ROW with a BIGVARCHAR value of length 0xFFFF → NULL. Length 0x0000 → empty string (not NULL). INTN length 0 → NULL.
- Disposition: test

### GEN-006
- Section: 2.2.4.2.1.4 (line 1555)
- Quote: "Currently there are two variable count tokens. COLMETADATA (section 2.2.7.4) and ALTMETADATA (section 2.2.7.1) both use a 2-byte count."
- Applies to 7.1 client: parse
- Test idea: COLMETADATA with Count = 0x0002 (LE `02 00`) → two ColumnData entries are walked.
- Disposition: test

### GEN-007
- Section: 2.2.5.1 FRESERVEDBIT (line 1683)
- Quote: "FRESERVEDBIT fields SHOULD be set to %b0 and MUST be ignored on receipt."
- Applies to 7.1 client: parse
- Test idea: COLMETADATA Flags with the 7.1-reserved bits set (0x0020, 0x0100, 0xE000). The client must decode the column identically to Flags = 0.
- Disposition: test

### GEN-008
- Section: 2.2.5.1 Notes (line 1699)
- Quote: "All integer types are represented in reverse byte order (little-endian) unless otherwise specified."
- Applies to 7.1 client: parse
- Test idea: DONE row count `2A 00 00 00` → 42. Error Number `45 16 00 00` → 5701.
- Disposition: test

### GEN-009
- Section: 2.2.5.1.1 (line 1708)
- Quote: "the first listed flag is placed in the least significant bit position" ... "FLAGRULE = F0 ... F15 will have the following order on the wire: F7F6F5F4F3F2F1F0 F15F14F13F12F11F10F9F8."
- Applies to 7.1 client: parse (COLMETADATA/RETURNVALUE Flags are LE USHORTs with fNullable = bit 0)
- Test idea: Flags bytes `01 00` → nullable. `00 01` → bit 8 (reserved in 7.1) → ignored.
- Disposition: test

### GEN-010
- Section: 2.2.5.2 (line 1792)
- Quote: "Note that the lengths of B_VARCHAR and US_VARCHAR are given in Unicode characters."
- Applies to 7.1 client: parse
- Test idea: ColName B_VARCHAR `03 62 00 61 00 72 00` → "bar". 3 characters means 6 bytes are consumed, not 3.
- Disposition: test

### GEN-011
- Section: 2.2.5.2 (line 1803)
- Quote: "If the value of the length field is zero, then no data follows the length field." (B_VARBYTE/US_VARBYTE/L_VARBYTE)
- Applies to 7.1 client: parse
- Test idea: ENVCHANGE type 7 with OldValue `00` → empty old collation, and the next token parses correctly.
- Disposition: test

### TOK-CINF-001
- Section: 2.2.7.3 (line 5183)
- Quote: "Describes the column information in browse mode [MSDN-BROWSE], sp_cursoropen, and sp_cursorfetch." ... "The token value is 0xA5." ... "The TABNAME token contains the actual table name associated with COLINFO."
- Applies to 7.1 client: parse (at minimum, skip by Length)
- Test idea: `SELECT ... FOR BROWSE` style stream: COLMETADATA TABNAME COLINFO ROW DONE → the client must skip or record COLINFO and still parse the rows.
- Disposition: test

### TOK-CINF-002
- Section: 2.2.7.3 (line 5190)
- Quote: "Length = USHORT ColNum = BYTE TableNum = BYTE Status = BYTE ColName = B_VARCHAR ColProperty = ColNum TableNum Status [ColName]" ... "The ColProperty element is repeated for each column in the result set." ... Length: "The actual data length, in bytes, of the ColProperty stream. The length does not include token type and length field."
- Applies to 7.1 client: parse
- Test idea: `A5 06 00 01 01 00 02 01 00` (2 columns, no names) → 6 bytes are consumed.
- Disposition: test

### TOK-CINF-003
- Section: 2.2.7.3 (line 5221)
- Quote: "TableNum: The number of the base table that the column was derived from. The value is 0 if the value of Status is EXPRESSION." / "0x4: EXPRESSION ... 0x8: KEY ... 0x10: HIDDEN ... 0x20: DIFFERENT_NAME" / "ColName: The base column name. This only occurs if DIFFERENT_NAME is set in Status."
- Applies to 7.1 client: parse
- Test idea: A ColProperty with Status 0x20 followed by B_VARCHAR "realname", and another with Status 0x08 and no name. The client must read the name only when bit 0x20 is set.
- Garbled: the parameter table is shifted. The text for "Length" is printed next to ColNum, and ColNum's next to TableNum. The mapping above is reconstructed from the order of the descriptions.
- Disposition: test

### TOK-CMD-001
- Section: 2.2.7.4 (line 5249)
- Quote: "The token value is 0x81." ... "This token is used to tell the client the data type and length of the column data. It describes the format of the data found in a ROW data stream." ... "All COLMETADATA data streams are grouped together."
- Applies to 7.1 client: parse
- Test idea: The golden SQL batch response (7.1 variant, section F) → one column "bar" of type varchar(3).
- Disposition: test

### TOK-CMD-002
- Section: 2.2.7.4 (line 5259)
- Quote: "UserType = USHORT/ULONG; (Changed to ULONG in TDS 7.2)"
- Applies to 7.1 client: parse. **The UserType is 2 bytes in 7.1.**
- Test idea: `81 01 00 | 00 00 | 00 00 | A7 03 00 09 04 D0 00 34 | 03 62 00 61 00 72 00`. If the client reads a 4-byte UserType it will misparse the Flags and TYPE_INFO.
- Disposition: test

### TOK-CMD-003
- Section: 2.2.7.4 (line 5385)
- Quote: "The size of the Flags parameter is always fixed at 16 bits regardless of the TDS version. Each of the 16 bits of the Flags parameter is interpreted based on the TDS version negotiated during login. Bit flags, in least significant bit order:"
- Applies to 7.1 client: parse
- Test idea: Flags is always 2 bytes. Only the bits defined for 7.1 are interpreted: fNullable 0x0001, fCaseSen 0x0002, usUpdateable 0x000C, fIdentity 0x0010, usReservedODBC 0x00C0. All others are reserved (see layouts, section E).
- Disposition: test

### TOK-CMD-004
- Section: 2.2.7.4 (line 5389)
- Quote: "fNullable is a bit flag. Its value is 1 if the column is nullable." / "fCaseSen is a bit flag. Set to 1 for string columns with binary collation and always for the XML data type. Set to 0 otherwise." / "usUpdateable is a 2-bit field. Its value is 0 if column is read-only, 1 if column is read/write and 2 if updateable is unknown." / "fIdentity is a bit flag. Its value is 1 if the column is an identity column."
- Applies to 7.1 client: parse
- Test idea: Flags `19 00` (0x0019 = nullable + updateable=2 (bits 2–3 = 10b → 0x08) + identity 0x10) → nullable, updateable unknown, identity.
- Disposition: test

### TOK-CMD-005
- Section: 2.2.7.4 (lines 5291–5305 Flags ABNF; field annotations 5265–5275)
- Quote: "Flags = fNullable fCaseSen usUpdateable fIdentity (FRESERVEDBIT / fComputed) usReservedODBC (FRESERVEDBIT / fFixedLenCLRType) (usReserved / (FRESERVEDBIT fSparseColumnSet fEncrypted usReserved3)) ; (introduced in TDS 7.4) (FRESERVEDBIT / fHidden) (FRESERVEDBIT / fKey) (FRESERVEDBIT / fNullableUnknown)"
- Applies to 7.1 client: parse. In 7.1, bit 5 (fComputed), bit 8 (fFixedLenCLRType) and bits 13/14/15 (fHidden/fKey/fNullableUnknown) are FRESERVEDBIT. Bits 9–12 are usReserved. **Garbled:** in the per-field list (5261–5285) pdftotext shifted the "(introduced in TDS 7.x)" annotations by one line relative to the names. Read with the shift, they give: fComputed 7.2, usReserved "only exists in TDS 7.3.A and below", fSparseColumnSet 7.3.B, fEncrypted 7.4, usReserved3 7.4, fFixedLenCLRType 7.2, fHidden/fKey/fNullableUnknown 7.2. That reading agrees with the ABNF alternation and with the description text ("fSparseColumnSet, introduced in TDS version 7.3.B"). Confirm against the PDF before treating bits 13–15 as definitely 7.2.
- Test idea: The golden 7.2 SQL example has Flags `20 00` (fComputed). Replayed under 7.1, that bit must be ignored (no "computed" attribute surfaced and no error).
- Disposition: test

### TOK-CMD-006
- Section: 2.2.7.4 (lines 5307–5312, 5350, 5424)
- Quote: "NumParts = BYTE ; (introduced in TDS 7.2) PartName = US_VARCHAR ; (introduced in TDS 7.2) TableName = NumParts 1*PartName" ... "The TableName element is specified only if a text, ntext, or image column is included in the result set." ... "The fully qualified base table name for this column. It contains the table name length and table name. This exists only for text, ntext, and image columns."
- Applies to 7.1 client: parse. **Ambiguous for 7.1:** the COLMETADATA grammar gives only the multi-part form (marked 7.2). ALTMETADATA (line 5021) says explicitly "TableName = US_VARCHAR ; (removed in TDS 7.2) / (NumParts 1*PartName) ; (introduced in TDS 7.2)". By analogy, in 7.1 the COLMETADATA TableName is a **single US_VARCHAR** (USHORT char-count + UCS-2), present only for TEXT (0x23), NTEXT (0x63) and IMAGE (0x22) columns. Also, "only if a text, ntext, or image column is included in the result set" is per-column in practice ("This exists only for text, ntext, and image columns").
- Test idea: COLMETADATA with 2 columns [INT4, TEXT]. For the TEXT column: TYPE_INFO `23 <LONGLEN 4> <COLLATION 5>`, then TableName `0A 00 "dbo.mytable"` (10 chars), then ColName. The client must read a TableName only for the TEXT column.
- Disposition: test

### TOK-CMD-007
- Section: 2.2.7.4 (lines 5341, 5355)
- Quote: "ColumnData = UserType Flags TYPE_INFO [TableName] [CryptoMetaData] ColName" / "COLMETADATA = TokenType Count [CekTable] NoMetaData / (1*ColumnData)"
- Applies to 7.1 client: parse. CekTable and CryptoMetaData are 7.4 and only present when COLUMNENCRYPTION is negotiated, so they are **absent in 7.1**.
- Test idea: 7.1 COLMETADATA never contains a CekTable. Count is followed directly by the first UserType.
- Disposition: test

### TOK-CMD-008
- Section: 2.2.7.4 (line 5366, 5479); Appendix <41>
- Quote: "In the event that the client requested no metadata to be returned (see section 2.2.6.6 for information about the OptionFlags parameter in the RPCRequest token), the value of Count will be 0xFFFF. This has the same effect on Count as a zero value (for example, no ColumnData is sent)." / "NoMetaData = %xFF %xFF"
- Applies to 7.1 client: parse only if the client sets fNoMetaData in RPC (otherwise the server should not send it)
- Test idea: `81 FF FF` followed by ROW tokens → the client uses cached metadata, or errors if it has none. It must not try to read 65535 columns.
- Note: tdslite never sets fNoMetaData, so a conforming server never sends Count 0xFFFF to it. The test checks the "same effect as a zero value" rule: no ColumnData is walked for either Count.
- Disposition: test

### TOK-CMD-009
- Section: 2.2.7.4 (line 5381)
- Quote: "UserType: The user type ID of the data type of the column. Depending on the TDS version that is used, valid values are 0x0000 or 0x00000000, with the exceptions of data type timestamp (0x0050 or 0x00000050) and alias types (greater than 0x00FF or 0x000000FF)."
- Applies to 7.1 client: parse
- Test idea: A column with UserType `50 00` and TYPE_INFO BIGBINARY(8) → the client treats it as timestamp/rowversion, or at least as binary(8). UserType `00 01` → alias type, decoded by its TYPE_INFO.
- Disposition: test

### TOK-CMD-010
- Section: 2.2.7.4 (line 5428)
- Quote: "ColName: The column name. It contains the column name length and column name."
- Applies to 7.1 client: parse
- Test idea: ColName `00` (an unnamed expression column) → empty name accepted.
- Disposition: test

### TOK-DCLS-001
- Section: 2.2.7.5 (line 5489)
- Quote: "Introduced in TDS 7.4, the DATACLASSIFICATION token SHOULD describe the data classification of the query result set." ... "This token is sent by the server only if the client sends a DATACLASSIFICATION FeatureExt in the Login message and the server responds with a DATACLASSIFICATION FeatureExtAck."
- Applies to 7.1 client: not-7.1 (7.4; requires FeatureExt, which a 7.1 LOGIN7 cannot carry)
- Test idea: The server sends 0xA3 to a 7.1 client → unknown/unexpected token → the client closes with an error (SEQ-008).
- Scope: stands for every normative statement of 2.2.7.5, including "the query result set MUST contain output columns" and "This number MUST be the same number" of columns (lines 5489-5625).
- Disposition: n/a: not in TDS 7.1 (introduced in TDS 7.4)

### TOK-DONE-001
- Section: 2.2.7.6 (line 5639)
- Quote: "The token value is 0xFD." ... "As multiple SQL statements can be sent to the server in a single SQL batch, multiple DONE tokens can be generated. In this case, all but the final DONE token will have a Status value with DONE_MORE bit set"
- Applies to 7.1 client: parse
- Test idea: See SEQ-012.
- Disposition: test

### TOK-DONE-002
- Section: 2.2.7.6 (line 5645)
- Quote: "A DONE token is returned for each SQL statement in the SQL batch except variable declarations."
- Applies to 7.1 client: server-only. It describes which statements the server sends a DONE for. The client must simply not assume one result per statement, and tdslite never counts statements.
- Test idea: `DECLARE @x int; SELECT 1` → only one DONE (for the SELECT). The client must not expect a result per statement.
- Disposition: n/a: server-only (which statements produce a DONE; the client does not count statements)

### TOK-DONE-003
- Section: 2.2.7.6 (line 5647)
- Quote: "For execution of SQL statements within stored procedures, DONEPROC and DONEINPROC tokens are used in place of DONE tokens."
- Applies to 7.1 client: parse
- Test idea: A batch `EXEC sp` → DONEINPROC… DONEPROC… then DONE for the EXEC statement itself. The client must handle all three.
- Disposition: test

### TOK-DONE-004
- Section: 2.2.7.6 (line 5652)
- Quote: "TokenType = BYTE Status = USHORT CurCmd = USHORT DoneRowCount = LONG / ULONGLONG; (Changed to ULONGLONG in TDS 7.2) The type of the DoneRowCount element depends on the version of TDS."
- Applies to 7.1 client: parse. **In 7.1, DoneRowCount is a 4-byte LONG and DONE is 9 bytes in total.**
- Test idea: `FD 10 00 C1 00 05 00 00 00 FD 00 00 00 00 00 00 00 00` → two DONEs, the first with count 5. An 8-byte reader would swallow the second token.
- Disposition: test

### TOK-DONE-005
- Section: 2.2.7.6 (line 5671)
- Quote: "The Status field MUST be a bitwise 'OR' of the following: 0x00: DONE_FINAL. This DONE is the final DONE in the request. 0x1: DONE_MORE. This DONE message is not the final DONE message in the response. Subsequent data streams to follow."
- Applies to 7.1 client: parse
- Test idea: Status 0x0000 at the end of the message → response complete. Status 0x0001 → keep reading.
- Disposition: test

### TOK-DONE-006
- Section: 2.2.7.6 (line 5678)
- Quote: "0x2: DONE_ERROR. An error occurred on the current SQL statement. A preceding ERROR token SHOULD be sent when this bit is set."
- Applies to 7.1 client: parse
- Test idea: ERROR(…) DONE(0x0002) → the statement fails with that error. DONE(0x0002) with **no** preceding ERROR (allowed: SHOULD) → the client still reports a failure, with a generic error.
- Disposition: test

### TOK-DONE-007
- Section: 2.2.7.6 (line 5681); Appendix <43> (line 13968)
- Quote: "0x4: DONE_INXACT. A transaction is in progress." / <43>: "The 0x4: DONE_INXACT bit is not set by SQL Server and is reserved for future use."
- Applies to 7.1 client: parse (accept and ignore)
- Test idea: DONE status 0x0014 → handled exactly like 0x0010.
- Disposition: test

### TOK-DONE-008
- Section: 2.2.7.6 (line 5683, 5696)
- Quote: "0x10: DONE_COUNT. The DoneRowCount value is valid. This is used to distinguish between a valid value of 0 for DoneRowCount or just an initialized variable." / "The value of DoneRowCount is valid if the value of Status includes DONE_COUNT."
- Applies to 7.1 client: parse
- Test idea: DONE(0x0000, rowcount=7) → the client reports "no count", not 7. DONE(0x0010, 0) → reports 0 rows affected.
- Disposition: test

### TOK-DONE-009
- Section: 2.2.7.6 (line 5686)
- Quote: "0x20: DONE_ATTN. The DONE message is a server acknowledgement of a client ATTENTION message."
- Applies to 7.1 client: parse
- Test idea: See SEQ-014/018/019. Also: an unsolicited DONE(0x0020) when no attention was sent is unspecified, so log it and don't crash.
- Disposition: test
### TOK-DONE-010
- Section: 2.2.7.6 (line 5689)
- Quote: "0x100: DONE_SRVERROR. Used in place of DONE_ERROR when an error occurred on the current SQL statement, which is severe enough to require the result set, if any, to be discarded."
- Applies to 7.1 client: parse
- Test idea: COLMETADATA ROW ROW ERROR(class 20) DONE(0x0100) → the client discards or invalidates the rows already received and reports the error.
- Disposition: test

### TOK-DONE-011
- Section: 2.2.7.6 (line 5693)
- Quote: "CurCmd: The token of the current SQL statement. The token value is provided and controlled by the application layer, which utilizes TDS. The TDS layer does not evaluate the value."
- Applies to 7.1 client: parse (opaque)
- Test idea: CurCmd 0xC1 (SELECT, as in the examples), 0xE0, 0x00 → no behavioural difference.
- Disposition: test

### TOK-DONE-012
- Section: 2.2.7.6 (Status list)
- Quote: (Bits 0x40, 0x80 and 0x200–0x8000 are not defined for DONE. 0x80 DONE_RPCINBATCH is defined only for DONEPROC.)
- Applies to 7.1 client: parse. The spec has no explicit "ignore unknown bits" rule here. Recommendation: ignore them.
- Test idea: DONE status 0x0090 → treated as COUNT. The client does not crash.
- Disposition: test

### TOK-DIP-001
- Section: 2.2.7.7 (line 5713)
- Quote: "The token value is 0xFF." / "A DONEINPROC token is sent for each executed SQL statement within a stored procedure." / "A DONEINPROC token MUST be followed by another DONEPROC token or a DONEINPROC token."
- Applies to 7.1 client: parse. The golden RPC example (4.9) actually has DONEINPROC → RETURNSTATUS → DONEPROC, so the "MUST be followed by" rule evidently allows intervening non-DONE tokens (rows, RETURNSTATUS, RETURNVALUE, ERROR/INFO). **Ambiguity:** strict reading versus the spec's own example. The client should not enforce it strictly.
- Test idea: Replay the 4.9 7.1-variant vector. The client must accept RETURNSTATUS between DONEINPROC and DONEPROC.
- Disposition: test

### TOK-DIP-002
- Section: 2.2.7.7 (line 5718)
- Quote: "DoneRowCount = LONG / ULONGLONG; (Changed to ULONGLONG in TDS 7.2)"
- Applies to 7.1 client: parse (9 bytes total in 7.1)
- Test idea: `FF 11 00 C1 00 01 00 00 00` → MORE|COUNT, 1 row.
- Disposition: test

### TOK-DIP-003
- Section: 2.2.7.7 (line 5737)
- Quote: "0x1: DONE_MORE. This DONEINPROC message is not the final DONE/DONEPROC/DONEINPROC message in the response; more data streams are to follow." / "0x2: DONE_ERROR. An error occurred on the current SQL statement or execution of a stored procedure was interrupted. A preceding ERROR token SHOULD be sent when this bit is set." / "0x4: DONE_INXACT" / "0x10: DONE_COUNT" / "0x100: DONE_SRVERROR"
- Applies to 7.1 client: parse. Note that DONE_FINAL and DONE_ATTN are **not** listed for DONEINPROC.
- Test idea: DONEINPROC(0x0012) after an ERROR → that statement in the proc failed. The proc continues to DONEPROC.
- Disposition: test

### TOK-DP-001
- Section: 2.2.7.8 (line 5782)
- Quote: "The token value is 0xFE." / "A DONEPROC token is sent when all the SQL statements within a stored procedure have been executed." / "A DONEPROC token can be followed by another DONEPROC token or a DONEINPROC only if the DONE_MORE bit is set in the Status value." / "There is a separate DONEPROC token sent for each stored procedure called."
- Applies to 7.1 client: parse
- Test idea: Two RPCs in one message → DONEPROC(0x0001…) … DONEPROC(0x0000). The client yields 2 RPC results.
- Disposition: test

### TOK-DP-002
- Section: 2.2.7.8 (line 5794)
- Quote: "DoneRowCount = LONG / ULONGLONG; (Changed to ULONGLONG in TDS 7.2)"
- Applies to 7.1 client: parse (9 bytes total)
- Test idea: `FE 00 00 E0 00 00 00 00 00` → final, no count.
- Disposition: test

### TOK-DP-003
- Section: 2.2.7.8 (line 5820)
- Quote: "0x00: DONE_FINAL. This DONEPROC is the final DONEPROC in the request." / "0x1: DONE_MORE" / "0x2: DONE_ERROR. An error occurred on the current stored procedure." / "0x4: DONE_INXACT" / "0x10: DONE_COUNT" / "0x80: DONE_RPCINBATCH. This DONEPROC message is associated with an RPC within a set of batched RPCs. This flag is not set on the last RPC in the RPC batch." / "0x100: DONE_SRVERROR"
- Applies to 7.1 client: parse
- Test idea: Batched RPC: DONEPROC(0x0081) then DONEPROC(0x0000) → the client separates the results at the 0x80 boundary.
- Disposition: test

### TOK-ENV-001
- Section: 2.2.7.9 (line 5861)
- Quote: "The token value is 0xE3." / "Includes old and new environment values."
- Applies to 7.1 client: parse
- Test idea: See the golden login response.
- Disposition: test

### TOK-ENV-002
- Section: 2.2.7.9 (line 5894, 5915)
- Quote: "TokenType = BYTE Length = USHORT Type = BYTE EnvValueData = Type NewValue [OldValue]" / "Length: The total length of the ENVCHANGE data stream (EnvValueData)."
- Applies to 7.1 client: parse. Length covers Type+NewValue+OldValue and excludes the token byte and Length itself (the example `E3 1B 00` covers 27 bytes).
- Test idea: An unknown Type (e.g. 0x63) with Length=3 `E3 03 00 63 00 00` → the client skips 3 bytes and continues. Recommended; the spec does not say this explicitly.
- Disposition: test

### TOK-ENV-003
- Section: 2.2.7.9 (line 5917)
- Quote: "Note Types 8 to 19 were introduced in TDS 7.2. Type 20 was introduced in TDS 7.4." / "1: Database 2: Language 3: Character set 4: Packet size 5: Unicode data sorting local id 6: Unicode data sorting comparison flags 7: SQL Collation"
- Applies to 7.1 client: parse **types 1–7 only**. The transaction types (8 Begin, 9 Commit, 10 Rollback, 11 Enlist DTC, 12 Defect), 13 mirroring, 15–19 and 20 routing are **not-7.1**. Notably, **BEGIN/COMMIT/ROLLBACK TRAN ENVCHANGEs (8/9/10) do not exist in 7.1.**
- Test idea: At 7.1, run `BEGIN TRAN` against a fake server sending no ENVCHANGE → the client works. A fake server sending type 8 → the client skips by Length (robustness).
- Disposition: test

### TOK-ENV-004
- Section: 2.2.7.9 (line 5865)
- Quote: "Type 4 (Packet size) is sent in response to a LOGIN7 message. The server MAY send a value different from the packet size requested by the client. That value MUST be greater than or equal to 512 and smaller than or equal to 32767. Both the client and the server MUST start using this value for packet size with the message following the login response message."
- Applies to 7.1 client: parse + emit
- Test idea: The login response carries ENVCHANGE 4 NewValue "512" (B_VARCHAR `03 35 00 31 00 32 00`). The next client request must be split into packets of at most 512 bytes. A value of "100" or "40000" violates the server MUST, so the client should reject or clamp it, never overflow a buffer.
- Disposition: test

### TOK-ENV-005
- Section: 2.2.7.9 table (lines 5958–6000), Notes line 6039; example 4.4
- Quote: "For types 1, 2, 3, 4, 5, 6, 13, and 19, the payload is a Unicode string; the LENGTH always reflects the number of bytes."
- Applies to 7.1 client: parse. For types 1, 2, 3, 4: NEWVALUE = B_VARCHAR, OLDVALUE = B_VARCHAR. For types 5 and 6: NEWVALUE = B_VARCHAR, OLDVALUE = %x00. For type 7: NEWVALUE = B_VARBYTE, OLDVALUE = B_VARBYTE.
- **Garbled:** the extraction of the Type/Old/New table interleaves three columns. The mapping above is reconstructed by reading each column in order: new values are 6×B_VARCHAR then B_VARBYTE; old values are 4×B_VARCHAR, %x00, %x00, then B_VARBYTE. It is consistent with the 4.4 example (types 1, 2, 4 and 7).
- Test idea: Database change `E3 1B 00 01 06 m.a.s.t.e.r 06 m.a.s.t.e.r` → current db "master". Packet size is a decimal **string** "4096", not an integer. Language old value may be empty (`00`).
- Disposition: test

### TOK-ENV-006
- Section: 4.4 example; 2.2.7.9 type 7
- Quote: (example) `E3 08 00 07 05 09 04 D0 00 34 00`: Type 07, NewValue B_VARBYTE len 5 = `09 04 D0 00 34`, OldValue len 0.
- Applies to 7.1 client: parse. The new value is a 5-byte COLLATION (2.2.5.1.2: LCID 20 bits + ColFlags + Version 4 bits + SortId BYTE).
- Test idea: The client records the default collation from `09 04 D0 00 34`. LCID is the low 20 bits = 0x00409 (1033). Bits 20–23 come from the 0xD nibble = 1101b. In the ColFlags ABNF order (fIgnoreCase, fIgnoreAccent, fIgnoreKana, fIgnoreWidth, ...) that means IgnoreCase=1, IgnoreAccent=0, IgnoreKana=1, IgnoreWidth=1. Binary flags 0, Version 0, SortId 0x34 (52). The client uses this to decode non-Unicode varchar.
- Disposition: test

### TOK-ENV-007
- Section: 2.2.7.9 Notes (line 6042)
- Quote: "ENVCHANGE types 3, 5, and 6 are only sent back to clients running TDS 7.0 or earlier."
- Applies to 7.1 client: parse-tolerant. A compliant server will not send them to a 7.1 client, but a 7.1 client should still skip them.
- Test idea: The server sends type 3 "iso_1" / type 5 "1033" / type 6 "196609". The client continues normally.
- Disposition: test

### TOK-ENV-008
- Section: 2.2.7.9 Notes (line 6044)
- Quote: "For Types 8, 9, 10, 11, and 12, the ENVCHANGE event is returned only if the transaction lifetime is controlled by the user ... For transactions started/committed under auto commit, no stream is generated. For operations that change only the value of @@trancount, no ENVCHANGE stream is generated."
- Applies to 7.1 client: not-7.1 (types introduced in 7.2)
- Test idea: N/A for 7.1. With 7.2+ these would carry an 8-byte transaction descriptor.
- Disposition: n/a: not in TDS 7.1 (introduced in TDS 7.2: ENVCHANGE types 8-12)

### TOK-ENV-009
- Section: 2.2.7.9 Notes (line 6052, 6061)
- Quote: "The payload of NEWVALUE for ENVCHANGE types 8, 11, and 17 and the payload of OLDVALUE for ENVCHANGE types 9, 10, and 12 is a ULONGLONG." / "LENGTH for ENVCHANGE type 15 is sent as 0x01 indicating only the length of the type token. Client drivers are responsible for reading the additional payload if type is 15."
- Applies to 7.1 client: not-7.1. Recorded because a generic "skip by Length" parser would desync on type 15. **Inconsistency:** the garbled table appears to put B_VARBYTE in OLDVALUE for type 11 and NEWVALUE for type 12, which contradicts this note. The extraction cannot settle it.
- Test idea: N/A for 7.1. Document that type 15 cannot be skipped by Length.
- Disposition: n/a: not in TDS 7.1 (introduced in TDS 7.2: ENVCHANGE types 8-17)

### TOK-ENV-010
- Section: 2.2.7.9 Notes (line 6074, 6077)
- Quote: "ENVCHANGE type 18 always produces empty (0x00) old and new values. It simply acknowledges completion of execution of a RESETCONNECTION/RESETCONNECTIONSKIPTRAN request." / "ENVCHANGE type 19 is sent after LOGIN and after /RESETCONNECTION/RESETCONNECTIONSKIPTRAN when a client has requested use of user instances. It is sent prior to the LOGINACK token."
- Applies to 7.1 client: not-7.1 (types 18 and 19 were introduced in 7.2, even though the RESETCONNECTION status bit exists from 7.1 per 2.2.3.1.2)
- Test idea: If the client sets RESETCONNECTION (0x08) at 7.1, it must **not** wait for an ENVCHANGE 18. A fake 7.1 server doesn't send one.
- Disposition: n/a: not in TDS 7.1 (introduced in TDS 7.2: ENVCHANGE types 18, 19; tdslite never sets RESETCONNECTION either)

### TOK-ENV-011
- Section: 2.2.7.9 table rows 13, 20 (lines 5971, 6019–6035)
- Quote: "PARTNER_NODE = B_VARCHAR NEWVALUE = PARTNER_NODE" / "Protocol = BYTE ProtocolProperty = USHORT AlternateServer = US_VARCHAR ... Protocol MUST be 0, specifying TCP-IP protocol. ... A ProtocolProperty value of zero is not allowed when Protocol is TCP-IP. ... RoutingDataValueLength = USHORT ... RoutingData = RoutingDataValueLength [RoutingDataValue] NEWVALUE = RoutingData" ; type 20 OLDVALUE = "%x00 %x00"
- Applies to 7.1 client: not-7.1 (13 is 7.2+; 20 needs fReadOnlyIntent at 7.1 — SEQ-021)
- Test idea: N/A unless read-only intent is implemented.
- Disposition: n/a: not in TDS 7.1 (introduced in TDS 7.2: type 13; type 20 needs read-only intent, an optional feature tdslite does not implement)

### TOK-ERR-001
- Section: 2.2.7.10 (line 6094)
- Quote: "The token value is 0xAA." / "TokenType = BYTE Length = USHORT Number = LONG State = BYTE Class = BYTE MsgText = US_VARCHAR ServerName = B_VARCHAR ProcName = B_VARCHAR LineNumber = USHORT / LONG; (Changed to LONG in TDS 7.2)"
- Applies to 7.1 client: parse. **LineNumber is a 2-byte USHORT in 7.1.**
- Test idea: `AA 12 00 | 9C 4E 00 00 | 01 | 10 | 03 00 61 00 62 00 63 00 | 00 | 00 | 05 00` followed by `FD 02 00 00 00 00 00 00 00`. Length 0x12 = 18 = 4+1+1+(2+6)+1+1+2. The client reports number 20124, state 1, class 16, text "abc", line 5, then a failed statement. A 4-byte LineNumber reader would swallow `FD 02` and desync.
- Disposition: test

### TOK-ERR-002
- Section: 2.2.7.10 (line 6132)
- Quote: "Length: The total length of the ERROR data stream, in bytes."
- Applies to 7.1 client: parse. The example (INFO, the same layout) shows Length excludes the token byte and the Length field.
- Test idea: The client should use Length to bound the parse and detect inconsistency (e.g. Length smaller than the encoded strings → protocol error).
- Disposition: test

### TOK-ERR-003
- Section: 2.2.7.10 (line 6136–6147)
- Quote: "State: The error state, used as a modifier to the error number." / "Class: The class (severity) of the error. A class of less than 10 indicates an informational message." / "LineNumber: ... Line numbers begin at 1. If the line number is not applicable to the message, the value of LineNumber is 0."
- Applies to 7.1 client: parse
- Test idea: An ERROR token with Class 5 → the client may surface it as informational. LineNumber 0 → "n/a".
- Disposition: test

### TOK-ERR-004
- Section: 2.2.7.10 severity table (line 6149–6230)
- Quote: "Error messages with a severity level of 19 or higher stop the execution of the current SQL batch." ... (20–25) "These are fatal errors, which means the Database Engine task that was executing a SQL batch is no longer running. ... In most cases, the application connection to the instance of the Database Engine can also terminate."
- Applies to 7.1 client: parse
- Test idea: ERROR class 20 + DONE(0x0102 or 0x0100), then the server closes TCP. The client reports the error and marks the connection dead.
- Garbled: the class/description columns in the severity table are misaligned (lines 6149–6229). The level-to-description mapping cannot be trusted from the extraction, except where the text names levels explicitly (19, 19–25, 22, 23).
- Disposition: test

### TOK-ERR-005
- Section: 2.2.7.10 (line 6232)
- Quote: "If an error is produced within a result set, the ERROR token is sent before the DONE token for the SQL statement, and such DONE token is sent with the error bit set."
- Applies to 7.1 client: parse
- Test idea: COLMETADATA ROW ERROR DONE(0x0002) → the client delivers 1 row and then the error, in that order.
- Disposition: test

### TOK-ERR-006
- Section: Appendix <48>, <49>, <50> (lines 14009–14014)
- Quote: "Numbers less than 20001 are reserved by SQL Server." / "SQL Server does not raise system errors with severities of 0 through 9." / "For compatibility reasons, SQL Server converts severity 10 to severity 0 before returning the error information to the calling application."
- Applies to 7.1 client: parse (informational; INFO tokens commonly carry Class 0 as in the 4.4 example)
- Test idea: INFO with Class 0 (as in the golden login) → treated as an info message, not an error.
- Disposition: test

### TOK-FEA-001
- Section: 2.2.7.11 (line 6243)
- Quote: "Introduced in TDS 7.4, FEATUREEXTACK is used to send an optional acknowledge message to the client for features that are defined in FeatureExt. The token stream is sent only along with the LOGINACK in a Login Response message." / "If the client did not send a request for a specific feature but the FeatureId is returned, the client MUST consider it as a TDS Protocol error and MUST terminate the connection."
- Applies to 7.1 client: not-7.1. A 7.1 client sends no FeatureExt, so by the same principle any FEATUREEXTACK is a protocol error.
- Test idea: The login response contains `AE 01 00 00 00 00 FF` → the 7.1 client terminates the connection.
- Garbled: the FeatureId/description table (lines 6299–6529) is column-shifted. E.g. the FEDAUTH row's description is printed next to 0x02/0x04, and AZURESQLDNSCACHING is next to 0x0B/0xFF. Irrelevant for 7.1.
- Scope: stands for every normative statement of 2.2.7.11 (FeatureId/FeatureAckData rules, lines 6243-6529). All are 7.4 FeatureExt only.
- Disposition: n/a: not in TDS 7.1 (introduced in TDS 7.4: FEATUREEXTACK; a 7.1 LOGIN7 cannot carry FeatureExt)

### TOK-FAI-001
- Section: 2.2.7.12 (line 6545)
- Quote: "Introduced in TDS 7.4 ... This token MUST be the only token in a Federated Authentication Information message and MUST NOT be included in any other message type."
- Applies to 7.1 client: not-7.1
- Test idea: 0xEE received at 7.1 → protocol error, close.
- Disposition: n/a: not in TDS 7.1 (introduced in TDS 7.4: FEDAUTHINFO)

### TOK-INFO-001
- Section: 2.2.7.13 (line 6637)
- Quote: "The token value is 0xAB." / "TokenType = BYTE Length = USHORT Number = LONG State = BYTE Class = BYTE MsgText = US_VARCHAR ServerName = B_VARCHAR ProcName = B_VARCHAR LineNumber = USHORT / LONG; (Changed to LONG in TDS 7.2)"
- Applies to 7.1 client: parse. **LineNumber is a USHORT in 7.1.** In the golden login response this changes INFO Length 0x58 → 0x56.
- Test idea: The 7.1-variant login response (section F) → two INFO messages: 5701 "Changed database context to 'master'." and 5703 "Changed language setting to us_english.".
- Disposition: test

### TOK-INFO-002
- Section: 2.2.7.13 (line 6674–6683)
- Quote: "Length: The total length of the INFO data stream, in bytes." / "Number: The info number." / "State: The error state, used as a modifier to the info Number." / "Class: ... A class of less than 10 indicates an informational message." / "LineNumber: ... Line numbers begin at 1; therefore, if the line number is not applicable to the message as determined by the upper layer, the value of LineNumber will be 0."
- Applies to 7.1 client: parse
- Test idea: An INFO with non-empty ServerName "SRV" and ProcName "p" → the client exposes both.
- Disposition: test

### TOK-NBC-001
- Section: 2.2.7.15 (line 6765); Appendix <63> footnote (line 14089)
- Quote: "NBCROW, introduced in TDS 7.3.B, is used to send a row as defined by the COLMETADATA token (section 2.2.7.4) to the client with null bitmap compression." / "*SQL Server 2008 TDS version 0x03000A73 does not include support for NBCROW and fSparseColumnSet."
- Applies to 7.1 client: **not-7.1**
- Test idea: The server sends `D2 01 ...` to a 7.1 client → unexpected token → close with an error. It must not be mis-parsed as ROW.
- Disposition: n/a: not in TDS 7.1 (introduced in TDS 7.3.B: NBCROW)

### TOK-NBC-002
- Section: 2.2.7.15 (line 6770–6826)
- Quote: "In the null bitmap, a bit value of 1 means that the column is null and therefore not present in the row ... The null bitmap is always rounded up to the nearest multiple of 8 bits" ... "NullBitmapByteCount is equal to the smallest number of bytes needed to hold 'NullBitmapBitCount' bits."
- Applies to 7.1 client: not-7.1 (layout recorded for completeness). **Self-contradiction:** line 6812 says "The null bitmap indicates that a column is null using a zero bit". Every other sentence says 1 = null.
- Test idea: N/A for 7.1.
- Also: "NBCROW MUST NOT be used in BulkLoadBCP streams. NBCROW MUST NOT be used in TVP row streams." (line 6781).
- Disposition: n/a: not in TDS 7.1 (introduced in TDS 7.3.B: NBCROW)

### TOK-OFF-001
- Section: 2.2.7.16 (line 6862)
- Quote: "The token value is 0x78." / "The token was removed in TDS 7.2." / "TokenType = BYTE Identifier = USHORT OffSetLen = USHORT"
- Applies to 7.1 client: parse (exists in 7.1; fixed 4 data bytes, consistent with class xx11 10xx). It is sent in response to `SET OFFSETS`, which the client is unlikely to issue, but it must be skippable.
- Test idea: `78 2D 01 06 00` (an Identifier value, offset 6) in a batch response → the client skips 5 bytes and continues.
- Disposition: test

### TOK-OFF-002
- Section: 2.2.7.16 (line 6882)
- Quote: "Identifier: The keyword to which OffSetLen refers." / "OffsetLen: The offset in the SQL text buffer received by the server of the identifier. The SQL text buffer begins with an OffSetLen value of 0 (MOD 64 kilobytes if value of OffSet is larger than 64 kilobytes)."
- Applies to 7.1 client: parse
- Test idea: Informational only.
- Note: ROW and ALTROW say data types can be given by "COLMETADATA_TOKEN, ALTMETADATA_TOKEN, or OFFSET_TOKEN" (line 5169, 7199). OFFSET carries no TYPE_INFO, so this looks like a spec error.
- Disposition: test

### TOK-ORD-001
- Section: 2.2.7.17 (line 6902)
- Quote: "The token value is 0xA9." / "This token is sent only in the event that an ORDER BY clause is executed." / "TokenType = BYTE Length = USHORT ColNum = *USHORT" / "The ColNum element is repeated once for each column within the ORDER BY clause." / "Length: The total length of the ORDER data stream." / "ColNum: The column number in the result set."
- Applies to 7.1 client: parse (in 7.1 ColNum is USHORT; no version annotation)
- Test idea: `SELECT a,b FROM t ORDER BY 2,1` → COLMETADATA `A9 04 00 02 00 01 00` ROW… DONE. The client skips or records ORDER (number of ColNums = Length/2) and parses the rows.
- Disposition: test

### TOK-RST-001
- Section: 2.2.7.18 (line 6935)
- Quote: "Used to send the status value of an RPC (section 2.2.1.6) to the client. The server also uses this token to send the result status value of a T-SQL EXEC query." / "The token value is 0x79." / "This token MUST be returned to the client when an RPC is executed by the server."
- Applies to 7.1 client: parse
- Test idea: Batch `EXEC sp` → RETURNSTATUS appears inside a SQL batch response too. The client must accept it there, not only for RPC.
- Disposition: test

### TOK-RST-002
- Section: 2.2.7.18 (line 6951, 6965)
- Quote: "Value = LONG" / "Value: The return status value determined by the remote procedure. Return status MUST NOT be NULL."
- Applies to 7.1 client: parse (signed 32-bit LE)
- Test idea: `79 FF FF FF FF` → -1.
- Disposition: test

### TOK-ROW-001
- Section: 2.2.7.20 (line 7160)
- Quote: "Used to send a complete row, as defined by the COLMETADATA token (section 2.2.7.4), to the client." / "The token value is 0xD1." / "The ColumnData element is repeated once for each column of data."
- Applies to 7.1 client: parse
- Test idea: The golden SQL response row `D1 03 00 66 6F 6F` → "foo".
- Disposition: test

### TOK-ROW-002
- Section: 2.2.7.20 (line 7165–7179, 7193–7196)
- Quote: "TextPointer = B_VARBYTE Timestamp = 8BYTE Data = TYPE_VARBYTE ColumnData = [TextPointer Timestamp] Data" / "TextPointer and Timestamp MUST NOT be specified if the instance of type text/ntext/image is a NULL instance (GEN_NULL)." / "Timestamp: The time stamp of a text/image column. This is not present if the value of data is CHARBIN_NULL or GEN_NULL."
- Applies to 7.1 client: parse (text/ntext/image are 7.1 types)
- Test idea: TEXT column non-NULL: `10 <16-byte textptr> <8-byte timestamp> 03 00 00 00 61 62 63` → "abc". NULL: a single `00` (TextPointer length 0) and nothing else. The next column must parse correctly in both cases.
- Garbled: the grammar names and types are misaligned (lines 7165–7174). The reconstruction above follows NBCROW's cleaner grammar (lines 6790–6795).
- Disposition: test

### TOK-SS-001
- Section: 2.2.7.21 (line 7220)
- Quote: "The token value is 0xE4." / "This token stream MUST NOT be sent if the SESSIONRECOVERY feature is not negotiated on the connection." / "When this token stream is sent, the next token MUST be DONE (section 2.2.7.6) or DONEPROC (section 2.2.7.8) with DONE_FINAL."
- Applies to 7.1 client: not-7.1 (SESSIONRECOVERY is a 7.4 FeatureExt)
- Test idea: 0xE4 at 7.1 → protocol error.
- Scope: stands for every normative statement of 2.2.7.21 (SESSIONSTATE token rules, SeqNo/Status tracking, the fRecoverable rule at lines 7222-7305). All are SESSIONRECOVERY (7.4) only.
- Disposition: n/a: not in TDS 7.1 (introduced in TDS 7.4: SESSIONSTATE)

### TOK-SSPI-001
- Section: 2.2.7.22 (line 7315)
- Quote: "The SSPI token returned during the login process." / "The token value is 0xED." / "SSPIBuffer = US_VARBYTE" / "SSPIBuffer: The length of the SSPIBuffer and the SSPI buffer using B_VARBYTE format."
- Applies to 7.1 client: parse only if integrated auth is used. **Inconsistency:** the grammar says US_VARBYTE (USHORT length) but the description says "B_VARBYTE format". The USHORT form is the established reading; flag it.
- Test idea: A SQL-auth client receiving 0xED → unexpected, so close. An SSPI-capable client reads `ED <USHORT len> <bytes>`.
- Note: tdslite does no integrated authentication (an optional feature). The test checks only that an SSPI token (US_VARBYTE, USHORT length) is skipped by its length and does not desync the stream.
- Disposition: test

### TOK-TAB-001
- Section: 2.2.7.23 (line 7347)
- Quote: "Used to send the table name to the client only when in browser mode or from sp_cursoropen." / "The token value is 0xA4." / "The TableName element is repeated once for each table name in the query." / "Length: The actual data length, in bytes, of the TABNAME token stream. The length does not include token type and length field."
- Applies to 7.1 client: parse (or skip by Length)
- Test idea: `A4 <len> ...` followed by COLINFO and ROW → the client skips by Length and the rows still parse.
- Disposition: test

### TOK-TAB-002
- Section: 2.2.7.23 (line 7352–7363)
- Quote (as extracted, garbled): "TokenType = BYTE ; (introduced in TDS 7.1 Revision 1) / Length = USHORT ; (introduced in TDS 7.1 Revision 1) / NumParts ; (removed in TDS 7.1 Revision 1) / PartName = BYTE / TableName = US_VARCHAR ; (introduced in TDS 7.1 Revision 1) / AllTableNames = US_VARCHAR / (NumParts 1*PartName) = TableName"
- Applies to 7.1 client: parse. **Garbled:** names, types and annotations are interleaved. The most consistent reconstruction is NumParts = BYTE (introduced in 7.1 Rev 1); PartName = US_VARCHAR (introduced in 7.1 Rev 1); TableName = US_VARCHAR (removed in 7.1 Rev 1) / (NumParts 1*PartName) (introduced in 7.1 Rev 1); AllTableNames = *TableName.
  - **For 0x71000001 (= 7.1 Revision 1, see TOK-LACK-004), each TableName is NumParts BYTE followed by NumParts × US_VARCHAR.**
  - For plain 7.1 (0x07010000) it is a single US_VARCHAR.
  - This differs from COLMETADATA TableName, where multi-part arrives only in 7.2 (TOK-CMD-006). Verify against the PDF.
- Test idea: `A4 0D 00 | 02 | 03 00 64 00 62 00 6F 00 | 01 00 74 00` (one table name with 2 parts "dbo"."t"; Length 13 = 1+(2+6)+(2+2)). With the negotiated version 7.1 Rev 1, the client walks it with the multi-part rule. In all cases it must skip exactly Length bytes. Single-US_VARCHAR alternative for 0x07010000: `A4 0E 00 | 05 00 64 00 62 00 6F 00 2E 00 74 00` ("dbo.t").
- Disposition: test

### TOK-TVP-001
- Section: 2.2.7.24 (line 7396)
- Quote: "Used to send a complete table valued parameter (TVP) row, as defined by the TVP_COLMETADATA token from client to server." / "The token value is 0x01/1."
- Applies to 7.1 client: not-7.1, and client→server only (TVPs are 7.3+). It is never server-sent.
- Test idea: N/A.
- Disposition: n/a: not in TDS 7.1 (introduced in TDS 7.3: TVP_ROW, and it is client-to-server only)

### TOK-015
- Section: 2.2.4.2.1.3 (lines 1541-1544), added in review
- Quote: "A program that MUST pad a value to a fixed length typically adds blanks to the end of a char and binary zeros to the end of a binary."
- Applies to 7.1 client: informative (it describes what a program usually does; it is not a wire rule)
- Test idea: none.
- Disposition: n/a: informative

### TOK-ENV-012
- Section: 2.2.7.9 (lines 5870-5890), added in review
- Quote: "Type 13 (Database Mirroring) is sent in response to a LOGIN7 message whenever connection is requested to a database that it is being served as primary in real-time log shipping." / "Type 15 (Promote Transaction) is sent in response to transaction manager requests with requests of type 6 (TM_PROMOTE_XACT)." / "Type 16 (Transaction Manager Address) is sent in response to transaction manager requests with requests of type 0 (TM_GET_DTC_ADDRESS)." / "If the server decides to send the Routing ENVCHANGE token, the Routing ENVCHANGE token MUST be sent after the LOGINACK token in the login response."
- Applies to 7.1 client: not-7.1 (types 13, 15, 16 are 7.2; type 20 is 7.4, or 7.1-7.3 with fReadOnlyIntent, which tdslite never sets). Server-side rules in any case.
- Test idea: none.
- Disposition: n/a: not in TDS 7.1 (introduced in TDS 7.2/7.4), and server-only

### TOK-CMD-011
- Section: 2.2.7.4 (lines 5430-5470), added in review
- Quote: "This table MUST be sent when COLUMNENCRYPTION is negotiated by client and server and is turned on." (CekTable) / "For a custom encryption algorithm, the EncryptionAlgo value MUST be set to 0 and the actual encryption algorithm MUST be inferred from the AlgoName. For all other values, AlgoName MUST NOT be sent." / "[AlgoName] MUST be sent when EncryptionAlgo = 0. For all other values of EncryptionAlgo, this field MUST NOT be sent." / "The normalization version to which plaintext data MUST be normalized."
- Applies to 7.1 client: not-7.1 (CekTable and CryptoMetaData exist only when COLUMNENCRYPTION is negotiated, 7.4)
- Test idea: none. A 7.1 COLMETADATA has no CekTable (TOK-CMD-007).
- Disposition: n/a: not in TDS 7.1 (introduced in TDS 7.4: column encryption)
