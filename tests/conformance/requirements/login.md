# Requirements: login

Extracted from [MS-TDS] rev 33.0 (`extras/docs/ms-tds-r33.0.pdf`). Each entry ends with a
`Disposition` line, checked by `tools/coverage.py`:

- `test`: one or more tests cite this ID in `TDS_SPEC` (deviations included).
- `n/a: <reason>`: does not bind tdslite as a TDS 7.1 client (not in 7.1, server-only,
  feature tdslite does not implement). Say which.
- `untestable: <reason>`: binds the client but cannot be observed through the harness.

Tests: `c02_login7.cpp` (LOGIN7), `c02b_prelogin.cpp` (PRELOGIN), `c03_login_response.cpp` (LOGINACK and the
login response). The login state machine (3.2.5.1-3.2.5.5) is in `statemachine.md`; the login response
sequence (2.2.2.2) in `sequencing.md`.

PRELOGIN: tdslite sends none (DEV-PRELOGIN). The PRELOGIN tests are written as the spec requires and are
skipped as DEV-PRELOGIN; they fail in strict mode until PRELOGIN is implemented, and then check it.

### EK-001
- Section: 2.2.5.7 (lines 2997-3000)
- Quote: "This rule applies only if the column encryption feature is negotiated by the client and the server and is turned ON."
- Applies to 7.1 client: not-7.1 (column encryption is a 7.4 FeatureExt; <24> says SQL 2000 does not support it)
- Test idea: none.
- Disposition: n/a: not in TDS 7.1 (column encryption is a TDS 7.4 feature extension)

### FED-001 (out of scope)
- Section: 2.2.6.3 (line 3186-3244)
- Quote: "Packet header type 0x08." "This message MUST not be sent for any values of bFedAuthLibrary that are not listed in this section." (also the Nonce echo rules)
- Applies to 7.1 client: not-7.1 (FEDAUTH needs the TDS 7.4 FeatureExt in LOGIN7. Footnote <16>, line 13831: "Federated Authentication and the FEDAUTH token are not supported by SQL Server.")
- Test idea: Negative test: the client never sends a type-0x08 packet.
- Disposition: n/a: not in TDS 7.1 (the FEDAUTH message needs the TDS 7.4 FeatureExt)

## LOGIN7 (2.2.6.4)

### LGN-001
- Section: 2.2.6.4 (line 3257)
- Quote: "Packet header type 0x10."
- Applies to 7.1 client: emit
- Test idea: Capture the first packet after the PRELOGIN response. Byte 0 is 0x10, and the last packet of the message has status bit 0x01 (EOM).
- Disposition: test

### LGN-002
- Section: 2.2.6.4 (line 3259)
- Quote: "The length of a LOGIN7 stream MUST NOT be longer than 128K-1(byte) bytes."
- Applies to 7.1 client: emit
- Test idea: Build a login with the maximum-length strings (128 chars each). Check that the LOGIN7 Length is at most 131071 and that the client rejects or truncates inputs that would exceed it.
- Disposition: test

### LGN-003
- Section: 2.2.6.4 (line 3261-3264)
- Quote: "The OffsetLength rule lists the offset from the start of the structure, and the length for each parameter. If the parameter is not used, the parameter length field MUST be 0. The data itself (for example, the Data rule) follows these parameters."
- Applies to 7.1 client: emit
- Test idea: With no database, language or app name set, the corresponding cch fields are 0x0000. Offsets are measured from the start of LOGIN7 (byte 0 of Length), not from the start of the packet.
- Disposition: test

### LGN-004
- Section: 2.2.6.4 (line 3266-3269, 3416-3419)
- Quote: "The first parameter of the OffsetLength rule (ibHostName) indicates the start of the variable length portion of this data stream. As such it MUST NOT be 0. This is required for forward compatibility (for example, later versions of TDS, with additional parameters, can be successfully skipped by down-level servers)." / "The only exception is ibHostName, which MUST always point to the beginning of the variable-length data in the login record even in the case where no variable-length data is included."
- Applies to 7.1 client: emit
- Test idea: Assert ibHostName != 0 and ibHostName == the size of the fixed portion the client emits (0x56 = 86 for a strict 7.1 layout, or 0x5E = 94 if the client emits the 7.2 tail). The test holds even when cchHostName = 0.
- Disposition: test

### LGN-005
- Section: 2.2.6.4 (line 3416-3418)
- Quote: "All variable-length fields in the login record are optional. This means that the length of the field can be specified as 0. If the length is specified as 0, then the offset MUST be ignored."
- Applies to 7.1 client: emit (the client may put any offset value when the length is 0. Convention, as in example 4.2: offset = current end of data.)
- Test idea: Informational. Do not assert the offset value when cch == 0, except for ibHostName.
- Disposition: n/a: server-only (binds the reader: when a length is 0 the offset is ignored, so any offset the client writes conforms)

### LGN-006
- Section: 2.2.6.4 (line 3437-3458)
- Quote: "LOGIN7 = Length TDSVersion PacketSize ClientProgVer ClientPID ConnectionID OptionFlags1 OptionFlags2 TypeFlags (FRESERVEDBYTE / OptionFlags3) ClientTimeZone ClientLCID OffsetLength Data [FeatureExt]"
- Applies to 7.1 client: emit. For 7.1 the 4th flag byte is FRESERVEDBYTE (OptionFlags3 starts in 7.2, see LGN-030) and FeatureExt is absent (7.4).
- Test idea: Parse the captured LOGIN7 with a strict 7.1 decoder. Field order and widths must match the layout in section "Byte layouts" below.
- Disposition: test

### LGN-007
- Section: 2.2.6.4 (line 3463-3464)
- Quote: "Length: The total length of the LOGIN7 structure."
- Applies to 7.1 client: emit
- Test idea: LOGIN7.Length (LE DWORD at offset 0) == packet-header Length − 8 for a single-packet login. In general it equals the sum of the payload bytes over all packets of the message.
- Disposition: test

### LGN-008
- Section: 2.2.6.4 (line 3466-3471) + footnote <17> (line 13834-13865) + <63> (line 14068-14094)
- Quote: "The highest TDS version being used by the client (for example, 0x00000071 for TDS 7.1). If the TDSVersion value sent by the client is greater than the value that the server recognizes, the server MUST use the highest TDS version that it can use. ... If the TDSVersion value sent by the client is lower than the highest TDS version the server recognizes, the server MUST use the TDS version sent by the client." Footnote <17>: "SQL Server 7.0 0x00000070 / SQL Server 2000 0x00000071 / SQL Server 2000 SP1 0x01000071 / 0x02000972 / 0x03000A73 / 0x03000B73 / 0x04000074". Footnote <63>: "Client to server 0x01000071 → Server to client 0x71000001" (and 0x00000071 → 0x07010000, 0x00000070 → 0x07000000, 0x02000972 → 0x72090002, ...).
- Applies to 7.1 client: emit (TDSVersion) and parse (LOGINACK TDSVersion)
- Test idea: The four bytes at LOGIN7 offset 4 are `01 00 00 71` (7.1 Rev 1). The footnote's "client to server" column is the wire byte sequence. Example 4.2 sends `02 00 09 72` for 0x02000972. Fake server: answer LOGINACK with TDSVersion bytes `71 00 00 01` (big-endian 0x71000001) and the client accepts it. Answer `07 01 00 00` (plain 7.1) or `07 00 00 00` (7.0) and check the client's documented behaviour (accept a downgrade or fail cleanly).
- Disposition: test

### LGN-009
- Section: 2.2.6.4 (line 3473-3475; column-garbled)
- Quote: "PacketSize: The packet size being requested by the client." / "For information about what the server sends to the client, see the LOGINACK token (section 2.2.7.14)."
- Applies to 7.1 client: emit; parse (the server's ENVCHANGE packet size)
- Test idea: Configure the packet size to 4096. LOGIN7 offset 8 = `00 10 00 00`, as in example 4.2. The fake server replies with ENVCHANGE packet size 8192, and later client packets are at most 8192 bytes.
- Disposition: test

### LGN-010
- Section: 2.2.6.4 (line 3476)
- Quote: "ClientProgVer: The version of the interface library (for example, ODBC or OLEDB) being used by the client."
- Applies to 7.1 client: emit (informational; any value)
- Test idea: Field present at offset 12 (DWORD). Example: `00 00 00 07`.
- Disposition: n/a: informative (any value conforms; tdslite sends 0x0BADC0DE by default)

### LGN-011
- Section: 2.2.6.4 (line 3477)
- Quote: "ClientPID: The process ID of the client application."
- Applies to 7.1 client: emit (informational)
- Test idea: Field present at offset 16. Example: `00 01 00 00`.
- Disposition: n/a: informative (any value conforms; tdslite sends 0 by default)

### LGN-012
- Section: 2.2.6.4 (line 3478-3479)
- Quote: "ConnectionID: The connection ID of the primary Server. Used when connecting to an "Always Up" backup server."
- Applies to 7.1 client: emit. The spec gives no value for an ordinary connection; a non-zero ConnectionID would claim a reconnect to an "Always Up" backup, so 0 is the reading tested.
- Test idea: Offset 20 = `00 00 00 00`.
- Disposition: test

### LGN-013
- Section: 2.2.6.4 (line 3481-3485) + <18> (line 13867)
- Quote: "OptionFlags1 ... Represented in least significant bit order. fByteOrder: The byte order used by client for numeric and datetime data types. 0 = ORDER_X86 1 = ORDER_68000" / <18> "The value "1" for fByteOrder is supported only by SQL Server 7.0."
- Applies to 7.1 client: emit
- Test idea: OptionFlags1 bit 0 == 0 (tdslite sends little-endian numerics).
- Disposition: test

### LGN-014
- Section: 2.2.6.4 (line 3486-3488)
- Quote: "fChar: The character set used on the client. 0 = CHARSET_ASCII 1 = CHARSET_EBCDIC"
- Applies to 7.1 client: emit
- Test idea: OptionFlags1 bit 1 == 0.
- Disposition: test

### LGN-015
- Section: 2.2.6.4 (line 3489-3492) + <19> (line 13869)
- Quote: "fFloat: The type of floating point representation used by the client. 0 = FLOAT_IEEE_754 1 = FLOAT_VAX 2 = ND5000" / <19> "SQL Server assumes fFloat to be FLOAT_IEEE_754 and ignores the other settings."
- Applies to 7.1 client: emit
- Test idea: OptionFlags1 bits 2-3 == 0b00.
- Disposition: test

### LGN-016
- Section: 2.2.6.4 (line 3493-3503)
- Quote: "fDumpLoad: Set is dump/load or BCP capabilities are needed by the client. 0 = DUMPLOAD_ON 1 = DUMPLOAD_OFF"
- Applies to 7.1 client: emit. Note the inverted sense: 0 means ON.
- Test idea: Record OptionFlags1 bit 4. Example 4.2 uses 0 (DUMPLOAD_ON). Either value is legal; check it matches the client's intent.
- Disposition: n/a: informative (either value conforms; tdslite sends 0 = DUMPLOAD_ON, like example 4.2)

### LGN-017
- Section: 2.2.6.4 (line 3505-3509)
- Quote: "fUseDB: Set if the client requires warning messages on execution of the USE SQL statement. If this flag is not set, the server MUST NOT inform the client when the database changes, and therefore the client will be unaware of any accompanying collation changes. 0 = USE_DB_OFF 1 = USE_DB_ON"
- Applies to 7.1 client: emit; parse (database ENVCHANGE is sent only when the bit is set)
- Test idea: OptionFlags1 bit 5. If the client tracks the current database or collation, it must set the bit (example 4.2 sets it: 0xE0). Fake server: send ENVCHANGE(database) after `USE x` and check the client updates its state.
- Disposition: n/a: informative (either value conforms; tdslite sends USE_DB_ON, and the database ENVCHANGE that asks for is accepted, see SEQ-002 and every login test)

### LGN-018
- Section: 2.2.6.4 (line 3511-3514)
- Quote: "fDatabase: Set if the change to initial database needs to succeed if the connection is to succeed. 0 = INIT_DB_WARN 1 = INIT_DB_FATAL"
- Applies to 7.1 client: emit
- Test idea: OptionFlags1 bit 6. Either value conforms; the tests check the client acts consistently with what it asked for: with INIT_DB_FATAL a database error comes without LOGINACK and the login fails; with INIT_DB_WARN the ERROR precedes a LOGINACK and the login succeeds.
- Disposition: test

### LGN-019
- Section: 2.2.6.4 (line 3516-3519)
- Quote: "fSetLang: Set if the client requires warning messages on execution of a language change statement. 0 = SET_LANG_OFF 1 = SET_LANG_ON"
- Applies to 7.1 client: emit
- Test idea: OptionFlags1 bit 7 (example 4.2 sets it).
- Disposition: n/a: informative (either value conforms; tdslite sends SET_LANG_ON)

### LGN-020
- Section: 2.2.6.4 (line 3305, 3521-3526)
- Quote: "fLanguage: Set if the change to initial language needs to succeed if the connect is to succeed. 0 = INIT_LANG_WARN 1 = INIT_LANG_FATAL"
- Applies to 7.1 client: emit (OptionFlags2 bit 0). The ABNF comment "(removed in TDS 7.2)" printed next to fLanguage is misaligned, see LGN-022. fLanguage is still bit 0 of OptionFlags2 in all versions per the OptionFlags2 rule.
- Test idea: OptionFlags2 bit 0 (example 4.2 sets it: OptionFlags2 = 0x03).
- Disposition: n/a: informative (either value conforms; tdslite sends INIT_LANG_FATAL)

### LGN-021
- Section: 2.2.6.4 (line 3527-3532) + <20> (line 13872)
- Quote: "fODBC: Set if the client is the ODBC driver. This causes the server to set ANSI_DEFAULTS to ON, CURSOR_CLOSE_ON_COMMIT and IMPLICIT_TRANSACTIONS to OFF, TEXTSIZE to 0x7FFFFFFF (2GB) (TDS 7.2 and earlier), TEXTSIZE to infinite (introduced in TDS 7.3), and ROWCOUNT to infinite. 0 = ODBC_OFF 1 = ODBC_ON" / <20> "For fODBC, SQL Server returns a value of zero for ROWCOUNT."
- Applies to 7.1 client: emit (OptionFlags2 bit 1). With 7.1 the server sets TEXTSIZE to 0x7FFFFFFF.
- Test idea: OptionFlags2 bit 1. Live-server test: with fODBC=1, `SELECT @@TEXTSIZE` returns 2147483647. With fODBC=0 it returns the server default (4096 on SQL Server unless the client sets it).
- Disposition: n/a: informative (either value conforms; tdslite sends ODBC_ON; the session settings it implies are server behaviour)

### LGN-022
- Section: 2.2.6.4 (line 3307-3317, 3533-3534)
- Quote: "OptionFlags2 = fLanguage fODBC (fTranBoundary / FRESERVEDBIT) (fCacheConnect / FRESERVEDBIT) fUserType fIntSecurity" (descriptions for fTranBoundary and fCacheConnect are empty in this revision)
- Applies to 7.1 client: emit. Bits 2 (fTranBoundary) and 3 (fCacheConnect) exist only before 7.2 and are reserved in 7.2+. The "(removed in TDS 7.2)" comments are printed on the fLanguage and fODBC lines, but the alternation shows they belong to fTranBoundary and fCacheConnect. The spec defines no meaning for them, so a 7.1 client should send 0.
- Test idea: OptionFlags2 bits 2-3 == 0.
- Disposition: test

### LGN-023
- Section: 2.2.6.4 (line 3535-3539)
- Quote: "fUserType: The type of user connecting to the server. 0 = USER_NORMAL--regular logins 1 = USER_SERVER--reserved 2 = USER_REMUSER--Distributed Query login 3 = USER_SQLREPL--replication login"
- Applies to 7.1 client: emit
- Test idea: OptionFlags2 bits 4-6 == 0b000.
- Disposition: test

### LGN-024
- Section: 2.2.6.4 (line 3540-3542)
- Quote: "fIntSecurity: The type of security required by the client. 0 = INTEGRATED_SECURTY_OFF 1 = INTEGRATED_SECURITY_ON"
- Applies to 7.1 client: emit (0 for SQL authentication)
- Test idea: OptionFlags2 bit 7 == 0 when username and password are used. With bit 7 = 0, cbSSPI must be 0.
- Disposition: test

### LGN-025
- Section: 2.2.6.4 (line 3319-3326, 3551-3558)
- Quote: "TypeFlags = fSQLType (FRESERVEDBIT / fOLEDB) (FRESERVEDBIT / fReadOnlyIntent) 2FRESERVEDBIT" / "fSQLType: The type of SQL the client sends to the server. 0 = SQL_DFLT 1 = SQL_TSQL"
- Applies to 7.1 client: emit. fSQLType is 4 bits (bits 0-3). The ABNF comment "(introduced in TDS 7.2)" sits on the fSQLType line, but the alternation shows only fOLEDB and fReadOnlyIntent are versioned, so the comment belongs to fOLEDB. fSQLType exists in 7.1.
- Test idea: TypeFlags bits 0-3 ∈ {0,1}.
- Disposition: test

### LGN-026
- Section: 2.2.6.4 (line 3320, 3560-3567) + <21>
- Quote: "fOLEDB: Set if the client is the OLEDB driver. This causes the server to set ANSI_DEFAULTS to ON, ... 0 = OLEDB_OFF 1 = OLEDB_ON"
- Applies to 7.1 client: not-7.1 (TypeFlags bit 4 is FRESERVEDBIT before 7.2, reading the misaligned comment against the alternation)
- Test idea: TypeFlags bit 4 == 0.
- Disposition: test

### LGN-027
- Section: 2.2.6.4 (line 3569-3572)
- Quote: "fReadOnlyIntent: This bit was introduced in TDS 7.4; however, TDS 7.1, 7.2, and 7.3 clients can also use this bit in LOGIN7 to specify that the application intent of the connection is read-only. The server SHOULD ignore this bit if the highest TDS version supported by the server is lower than TDS 7.4."
- Applies to 7.1 client: emit (optional, explicitly allowed for 7.1). Also see line 6082: ENVCHANGE type 20 "can be sent only if the fReadOnlyIntent bit is set" for 7.1-7.3 clients.
- Test idea: Default TypeFlags bit 5 == 0. If the API exposes read-only intent, bit 5 == 1. Fake server: send ENVCHANGE type 20 only when the bit was set.
- Disposition: n/a: optional feature tdslite does not implement: read-only application intent (TypeFlags bit 5 is sent as 0 by default)

### LGN-028
- Section: 2.2.6.4 (line 3326)
- Quote: "2FRESERVEDBIT" (TypeFlags bits 6-7)
- Applies to 7.1 client: emit
- Test idea: TypeFlags bits 6-7 == 0.
- Disposition: test

### LGN-029
- Section: 2.2.6.4 (line 3328-3343, 3453)
- Quote: "OptionFlags3 = (FRESERVEDBIT / fChangePassword) (FRESERVEDBIT / fSendYukonBinaryXML) (FRESERVEDBIT / fUserInstance) (FRESERVEDBIT / fUnknownCollationHandling) (FRESERVEDBIT / fExtension) 3FRESERVEDBIT" and in the stream definition "(FRESERVEDBYTE / OptionFlags3)"
- Applies to 7.1 client: emit. In 7.1 byte 27 is FRESERVEDBYTE. The five comments are compressed: fChangePassword 7.2, fSendYukonBinaryXML 7.2, fUserInstance 7.2, fUnknownCollationHandling 7.3, fExtension 7.4.
- Test idea: LOGIN7 byte 27 == 0x00 (example 4.2, a 7.2 login, also sends 0x00).
- Disposition: test

### LGN-030
- Section: 2.2.6.4 (line 3576-3580)
- Quote: "fChangePassword: Specifies whether the login request SHOULD change password. 0 = No change request. ibChangePassword MUST be 0. 1 = Request to change login's password."
- Applies to 7.1 client: not-7.1 (7.2). If the client emits the 7.2 tail anyway, see LGN-046.
- Test idea: OptionFlags3 bit 0 == 0.
- Disposition: test

### LGN-031
- Section: 2.2.6.4 (line 3582) + <22>
- Quote: "fSendYukonBinaryXML: 1 if XML data type instances are returned as binary XML."
- Applies to 7.1 client: not-7.1 (7.2; XML type is 7.2)
- Test idea: bit 1 == 0.
- Disposition: test

### LGN-032
- Section: 2.2.6.4 (line 3584)
- Quote: "fUserInstance: 1 if client is requesting separate process to be spawned as user instance."
- Applies to 7.1 client: not-7.1 (7.2)
- Test idea: bit 2 == 0.
- Disposition: test

### LGN-033
- Section: 2.2.6.4 (line 3586-3598)
- Quote: "fUnknownCollationHandling: This bit is used by the server to determine if a client is able to properly handle collations introduced after TDS 7.2. TDS 7.2 and earlier clients are encouraged to use this login packet bit. Servers MUST ignore this bit when it is sent by TDS 7.3 and later clients. ... 0 = The server MUST restrict the collations sent to a specific set of collations. It MAY disconnect or send an error if some other value is outside the specific collation set. The client MUST properly support all collations within the collation set. 1 = The server MAY send any collation that fits in the storage space. The client MUST be able to both properly support collations and gracefully fail for those it does not support."
- Applies to 7.1 client: ambiguous. The comment ordering marks the bit "introduced in TDS 7.3", and OptionFlags3 is reserved in 7.1, yet the text encourages "TDS 7.2 and earlier clients" to use it. Safe choice for 7.1: send 0. The client must still handle every collation in the restricted set (parse).
- Test idea: bit 3 == 0. Fake server: send COLMETADATA with an unusual LCID or SortId from the pre-2005 set and check the client decodes it, or fails gracefully for unsupported code pages.
- Disposition: test

### LGN-034
- Section: 2.2.6.4 (line 3600-3605)
- Quote: "fExtension: Specifies whether ibExtension/cbExtension fields are used. 0 = ibExtension/cbExtension fields are not used. The fields are treated the same as ibUnused/cchUnused. 1 = ibExtension/cbExtension fields are used."
- Applies to 7.1 client: not-7.1 (7.4)
- Test idea: bit 4 == 0, and ibUnused/cbUnused cb == 0.
- Disposition: test

### LGN-035
- Section: 2.2.6.4 (line 3607)
- Quote: "ClientTimeZone: This field is not used and can be set to zero."
- Applies to 7.1 client: emit
- Test idea: Offset 28 is a 4-byte field (any value; 0 recommended).
- Disposition: n/a: informative ("not used and can be set to zero"; tdslite sends 0)

### LGN-036
- Section: 2.2.6.4 (line 3345-3349, 3414, 3608-3611)
- Quote: "The language code identifier (LCID) value for the client collation. If ClientLCID is specified, the specified collation is set as the session collation. Note that the total ClientLCID is 4 bytes, which implies that there is no support for SQL Sort orders." / "Note The ClientLCID value is no longer used to set language parameters and is ignored."
- Applies to 7.1 client: emit. The ABNF `ClientLCID = LCID ColFlags Version` is garbled: per 2.2.5.1.2 (line 1739-1755), LCID = 20BIT, ColFlags = 8 bits, Version = 4BIT, which totals 4 bytes.
- Test idea: Offset 32, 4 bytes. Example: `09 04 00 00` (0x0409 en-US).
- Disposition: n/a: informative (the server ignores ClientLCID; tdslite sends 0)

### LGN-037
- Section: 2.2.6.4 (line 3621-3627)
- Quote: "ibHostname & cchHostName: The client machine name. ibUserName & cchUserName: The client user ID. ibPassword & cchPassword: The password supplied by the client. ibAppName & cchAppName: The client application name. ibServerName & cchServerName: The server name."
- Applies to 7.1 client: emit
- Test idea: Decode each (ib, cch) pair as UCS-2LE at LOGIN7+ib for 2*cch bytes, and compare with the configured hostname, user, app and server name.
- Disposition: test

### LGN-038
- Section: 2.2.6.4 (line 3628)
- Quote: "ibUnused & cbUnused: These parameters were reserved until TDS 7.4."
- Applies to 7.1 client: emit (reserved: cbUnused should be 0)
- Test idea: Offset 58 (cbUnused) == 0.
- Disposition: test

### LGN-039
- Section: 2.2.6.4 (line 3629-3640)
- Quote: "ibExtension & cbExtension: This points to an extension block. Introduced in TDS 7.4 when fExtension is 1. ... ibFeatureExtLong MUST be 0 if FeatureExt block does not exist. ... The client MUST NOT send more data than needed."
- Applies to 7.1 client: not-7.1 (7.4)
- Test idea: N/A (covered by LGN-038).
- Disposition: test

### LGN-040
- Section: 2.2.6.4 (line 3642)
- Quote: "ibCltIntName & cchCltIntName: The interface library name (ODBC or OLEDB)."
- Applies to 7.1 client: emit
- Test idea: The string at ibCltIntName matches the library name (example: "ODBC", cch 4).
- Disposition: test

### LGN-041
- Section: 2.2.6.4 (line 3644-3647)
- Quote: "ibLanguage & cchLanguage: The initial language (overrides the user ID's default language). ibDatabase & cchDatabase: The initial database (overrides the user ID's default database)."
- Applies to 7.1 client: emit
- Test idea: Set database "master". The UCS-2 string at ibDatabase == "master" and cchDatabase == 6.
- Disposition: test

### LGN-042
- Section: 2.2.6.4 (line 3649-3652)
- Quote: "ClientID: The unique client ID (created by using the NIC address). ClientID is the MAC address of the physical network layer. ... This value is mainly informational, and no processing steps on the server side use it."
- Applies to 7.1 client: emit (any 6 bytes)
- Test idea: 6 bytes at offset 72 (example `00 50 8B E2 B7 8F`).
- Disposition: n/a: informative ("mainly informational", any 6 bytes; tdslite sends zeros)

### LGN-043
- Section: 2.2.6.4 (line 3654-3662)
- Quote: "ibSSPI & cbSSPI: SSPI data. If cbSSPI < USHORT_MAX, then this length MUST be used for SSPI and cbSSPILong MUST be ignored. If cbSSPI == USHORT_MAX, then cbSSPILong MUST be checked. If cbSSPILong > 0, then that value MUST be used. If cbSSPILong ==0, then cbSSPI (USHORT_MAX) MUST be used."
- Applies to 7.1 client: emit (ibSSPI/cbSSPI exist in 7.1. cbSSPI = 0 for SQL authentication. cbSSPILong does not exist in 7.1.)
- Test idea: cbSSPI (offset 80) == 0 when fIntSecurity = 0.
- Disposition: test

### LGN-044
- Section: 2.2.6.4 (line 3664-3665, 4103)
- Quote: "ibAtchDBFile & cchAtchDBFile: The file name for a database that is to be attached during the connection process." / "cchAtchDBFile MUST specify at most 260 Unicode characters."
- Applies to 7.1 client: emit. Present in the 7.1 layout: the parameter details do not mark it as introduced later. The ABNF comment "(introduced in TDS 7.2)" printed beside ibAtchDBFile/cchAtchDBFile and cbSSPI is shifted down from ibChangePassword/cchChangePassword/cbSSPILong; see Garbled section.
- Test idea: Offsets 82/84 present, cchAtchDBFile == 0.
- Disposition: test

### LGN-045
- Section: 2.2.6.4 (line 3667-3671)
- Quote: "ibChangePassword & cchChangePassword: New password for the specified login. Introduced in TDS 7.2." / "cbSSPILong: Used for large SSPI data when cbSSPI==USHORT_MAX. Introduced in TDS 7.2."
- Applies to 7.1 client: not-7.1 (7.2). A strict 7.1 OffsetLength block ends after cchAtchDBFile, so the fixed part is 86 = 0x56 bytes. Example 4.2 is a 7.2 login (TDSVersion 0x72090002) and has the 94-byte (0x5E) header.
- Test idea: For TDSVersion 0x71000001, decide which layout the client emits. Strict 7.1 has ibHostName = 0x56. If the client emits the 7.2 tail (ibHostName = 0x5E), the extra 8 bytes must be ibChangePassword/cchChangePassword = 0 and cbSSPILong = 0, which a 7.1 server skips per LGN-004. Either way, check that the client's ibHostName agrees with where its data really starts.
- Disposition: test

### LGN-046
- Section: 2.2.6.4 (line 3578)
- Quote: "0 = No change request. ibChangePassword MUST be 0."
- Applies to 7.1 client: emit only if the client emits the 7.2 tail. Note that example 4.2 contradicts the rule: it sends fChangePassword = 0 with ibChangePassword = 0x0088 and cchChangePassword = 0.
- Test idea: If the tail is present, cchChangePassword == 0. Asserting ibChangePassword == 0 conflicts with example 4.2 and LGN-005, so make it a soft check.
- Disposition: test

### LGN-047
- Section: 2.2.6.4 (line 3421-3435, 3673-3706)
- Quote: "Data = *BYTE ... The actual variable-length data portion referred to by OffsetLength." / "FeatureExt ... Introduced in TDS 7.4."
- Applies to 7.1 client: emit (Data). FeatureExt, FeatureId, FeatureDataLen and FeatureData are not-7.1 (7.4).
- Test idea: After the last referenced string there are no further bytes: Length == max(ib + 2*cch) (or with cbSSPI bytes for SSPI). There is no 0xFF FeatureExt terminator.
- Disposition: test

### LGN-048
- Section: 2.2.6.4 FeatureExt table (line 3708-4091)
- Quote: "%0x01 (SESSIONRECOVERY) (introduced in TDS 7.4) ... %0x02 (FEDAUTH) ... %0x04 (COLUMNENCRYPTION) ... %0x05 (GLOBALTRANSACTIONS) ... %0x08 (AZURESQLSUPPORT) ... %0x09 (DATACLASSIFICATION) ... %0x0A (UTF8_SUPPORT) ... %0x0B (AZURESQLDNSCACHING) ... %xFF (TERMINATOR) This option signals the end of the FeatureExt feature and MUST be the feature's last option."
- Applies to 7.1 client: not-7.1 (all 7.4)
- Test idea: Negative: no FeatureExt in a 7.1 login. Fake server: if it sends a FEATUREEXTACK (0xAE) anyway, the client either fails cleanly or skips it. It must not crash.
- Disposition: test

### LGN-049
- Section: 2.2.6.4 Login Data Validation Rules (line 4093-4104)
- Quote: "cchHostName MUST specify at most 128 Unicode characters. cchUserName MUST specify at most 128 Unicode characters. cchPassword MUST specify at most 128 Unicode characters. cchAppName MUST specify at most 128 Unicode characters. cchServerName MUST specify at most 128 Unicode characters. cbExtension MUST NOT exceed 255 bytes. cchCltIntName MUST specify at most 128 Unicode characters. cchLanguage MUST specify at most 128 Unicode characters. cchDatabase MUST specify at most 128 Unicode characters. cchAtchDBFile MUST specify at most 260 Unicode characters. cchChangePassword MUST specify at most 128 Unicode characters."
- Applies to 7.1 client: emit (cbExtension and cchChangePassword do not apply to 7.1)
- Test idea: Pass a 129-character user name, host name and so on. The client either rejects it before sending or truncates it, and never emits cch > 128 (> 260 for AtchDBFile).
- Disposition: test

### LGN-050
- Section: 2.2.6.4 (line 4105-4106, 4114-4115)
- Quote: "The value at ibUserName--if specified--is semantically enclosed in brackets ([]) and MUST conform to the rules for valid delimited object identifiers. Login MUST fail otherwise." (same for ibDatabase)
- Applies to 7.1 client: server-only (the server validates). The client should pass the name through unquoted.
- Test idea: Database name containing `]`: the client sends it verbatim with no added brackets. Fake server: reply login failure, and the client surfaces the error.
- Disposition: test

### LGN-051
- Section: 2.2.6.4 (line 4117-4122)
- Quote: "Before submitting a password from the client to the server, for every byte in the password buffer starting with the position pointed to by ibPassword or ibChangePassword, the client SHOULD first swap the four high bits with the four low bits and then do a bit-XOR with 0xA5 (10100101). After reading a submitted password, for every byte in the password buffer ..., the server SHOULD first do a bit-XOR with 0xA5 (10100101) and then swap the four high bits with the four low bits."
- Applies to 7.1 client: emit
- Test idea: Password "sa" → UCS-2LE `73 00 61 00` → expected wire `92 A5 B3 A5` (computed with the stated algorithm; the spec has no password test vector because example 4.2 has cchPassword = 0). Fake server: de-obfuscate and compare with the configured password.
- Disposition: test

### LGN-052
- Section: 2.2.6.4 (line 3437-3458, 3612-3664) + Login Data Validation Rules (line 4093-4104)
- Quote: "OffsetLength = ibHostName cchHostName ibUserName cchUserName ibPassword cchPassword ibAppName cchAppName ibServerName cchServerName ibUnused cbUnused ibCltIntName cchCltIntName ibLanguage cchLanguage ibDatabase cchDatabase ClientID ibSSPI cbSSPI ibAtchDBFile cchAtchDBFile ..." / "OffsetLength: The variable portion of this message. A stream of bytes in the order shown, indicates the offset (from the start of the message) and length of various parameters" / "cchHostName MUST specify at most 128 Unicode characters."
- Applies to 7.1 client: emit. The table order is fixed, and the cch fields count Unicode (UCS-2) characters, which the data holds as UCS-2LE; cbSSPI and cbUnused count bytes. (Added in the sweep: the catalog only had the per-field descriptions.)
- Test idea: Decode each string through its own slot and compare with the configured value; a swapped slot or a byte count shows up as a wrong value.
- Disposition: test

## PRELOGIN (2.2.6.5)

### PRL-001
- Section: 2.2.6.5 (line 4132-4134, 4142)
- Quote: "A message sent by the client to set up context for login. The server responds to a client PRELOGIN message with a message of packet header type 0x04 and the packet data containing a PRELOGIN structure." / "Packet header type 0x12."
- Applies to 7.1 client: emit (type 0x12); parse (response type 0x04)
- Test idea: The first client packet has byte 0 == 0x12. Fake server: reply with type 0x04 and check the client accepts it. A reply of type 0x12 is a negative/robustness case (only TLS payloads use 0x12 from the server, in 7.2+).
- Disposition: test

### PRL-002
- Section: 2.2.6.5 (line 4136-4138)
- Quote: "In TDS 7.x, this message stream is also used to wrap the SSL handshake payload, if encryption is needed. In this scenario, where the PRELOGIN message is transporting the SSL handshake payload, the packet data is simply the raw bytes of the SSL handshake payload."
- Applies to 7.1 client: emit only if TLS is supported (tdslite: no TLS, so not applicable)
- Test idea: N/A without TLS.
- Disposition: n/a: optional feature tdslite does not implement: TDS 7.x encryption (TLS inside PRELOGIN)

### PRL-003
- Section: 2.2.6.5 (line 4196-4209)
- Quote: "PRELOGIN_OPTION = (PL_OPTION_TOKEN PL_OFFSET PL_OPTION_LENGTH) / TERMINATOR ... PRELOGIN = (*PRELOGIN_OPTION *PL_OPTION_DATA) / SSL_PAYLOAD"
- Applies to 7.1 client: both
- Test idea: Parse the client PRELOGIN as a 5-byte option table (token BYTE, offset USHORT BE, length USHORT BE) ended by 0xFF, followed by the data area. Each (offset, length) lies within the payload.
- Disposition: test

### PRL-004
- Section: 2.2.6.5 (line 4188-4194; ABNF garbled)
- Quote: "PL_OFFSET = USHORT ; big endian" / "PL_OPTION_LENGTH = USHORT ; big endian" / "PL_OPTION_TOKEN = BYTE ; token value representing the option" / "PL_OPTION_DATA = *BYTE ; actual data for the option"
- Applies to 7.1 client: both. Offsets are relative to the start of the PRELOGIN payload (example 4.1: the first data offset is 0x1A = 26 = 5 options × 5 + 1 terminator).
- Test idea: Assert the offset and length fields are big-endian. Fake server: answer with offsets in an unusual order (data not in token order) and check the client parses by offset, not by position.
- Disposition: test

### PRL-005
- Section: 2.2.6.5 Notes (line 4270-4271)
- Quote: "PL_OPTION_TOKEN VERSION is a required token, and it MUST be the first token sent as part of PRELOGIN. If this is not the case, the connection is closed by the server."
- Applies to 7.1 client: emit
- Test idea: The first option byte of the client PRELOGIN == 0x00. The fake server (per 3.3.5.1) closes if not.
- Disposition: test

### PRL-006
- Section: 2.2.6.5 Notes (line 4273-4274)
- Quote: "TERMINATOR is a required token, and it MUST be the last token of PRELOGIN_OPTION. TERMINATOR does not include length and bits specifying offset."
- Applies to 7.1 client: both
- Test idea: The client option table ends with a single 0xFF byte with nothing between it and the data area. Fake server: send a response with TERMINATOR, and a malformed one without it. The client must treat the malformed one as structurally invalid (STM-011).
- Disposition: test

### PRL-007
- Section: 2.2.6.5 (line 4214-4231)
- Quote: "VERSION 0x00 PL_OPTION_DATA = UL_VERSION US_SUBBUILD. UL_VERSION is composed of major version (1 byte), minor version (1 byte), and build number (2 bytes). It is represented in network byte order (big-endian)."
- Applies to 7.1 client: emit (own version); parse (server version: informational)
- Test idea: VERSION option length == 6. Example 4.1 sends `09 00 00 00 00 00` (9.0.0, subbuild 0). Fake server: send `0F 00 07 D0 00 00` and check the client's reported server version (if exposed) is 15.0.2000. US_SUBBUILD byte order is not stated.
- Disposition: test

### PRL-008
- Section: 2.2.6.5 (line 4221-4231)
- Quote: "On x86 platforms, UL_VERSION is prepared as follows: VER_SQL_BUILD = USHORT US_BUILD = SwapBytes (VER_SQL_BUILD); VER_SQL_MINOR = USHORT VER_SQL_MAJOR = USHORT UL_VERSION = US_BUILD / VER_SQL_MINOR / VER_SQL_MAJOR ... SwapBytes(0x106A)= 0x6A10."
- Applies to 7.1 client: emit (informational). The pseudo-code is unclear (it says MINOR and MAJOR are USHORT, which conflicts with "1 byte"). Treat the big-endian description in PRL-007 as authoritative.
- Test idea: None beyond PRL-007.
- Disposition: n/a: informative (pseudo-code for building UL_VERSION; PRL-007 states the wire format)

### PRL-009
- Section: 2.2.6.5 (line 4152, 4230-4233)
- Quote: "ENCRYPTION 0x01 ... PL_OPTION_DATA = B_FENCRYPTION" / "B_FENCRYPTION = BYTE"
- Applies to 7.1 client: both
- Test idea: The ENCRYPTION option length == 1.
- Disposition: test

### PRL-010
- Section: 2.2.6.5 Encryption (line 4285-4319)
- Quote: "Applies to only TDS 7.x ... ENCRYPT_OFF 0x00 Encryption is available but off. ENCRYPT_ON 0x01 Encryption is available and on. ENCRYPT_NOT_SUP 0x02 Encryption is not available. ENCRYPT_REQ 0x03 Encryption is required. ENCRYPT_EXT 0x20 This bit is reserved.<33> ENCRYPT_CLIENT_CERT 0x80 (ENCRYPT_OFF) or 0x81 (ENCRYPT_ON) or 0x83 (ENCRYPT_REQ) Certificate-based authentication is requested by the client." (the value and description columns are shifted by one row in the extract; reconstructed)
- Applies to 7.1 client: both (values 0x00-0x03). 0x20 and 0x80 are not used by a 7.1 client: <33> "The ENCRYPT_EXT bit is not supported by SQL Server and is ignored", and <34> says ENCRYPT_CLIENT_CERT is used only by SQL Server on Linux 2019+.
- Test idea: Client byte ∈ {0x00, 0x01, 0x02} (see PRL-011). A TLS-less client should send 0x02 (NOT_SUP).
- Disposition: test

### PRL-011
- Section: 2.2.6.5 (line 4321-4324)
- Quote: "The client sends the server the value ENCRYPT_OFF, ENCRYPT_NOT_SUP, or ENCRYPT_ON. The client can also request certificate-based authentication by sending the value ENCRYPT_CLIENT_CERT with ENCRYPT_OFF, ENCRYPT_ON, or ENCRYPT_REQ. The connection is terminated if the client sends ENCRYPT_CLIENT_CERT with ENCRYPT_NOT_SUP."
- Applies to 7.1 client: emit
- Test idea: The client never sends 0x03 or 0x82, even though the response table has an ENCRYPT_REQ client row.
- Disposition: test

### PRL-012
- Section: 2.2.6.5 (line 4326-4354; table badly garbled)
- Quote: "Depending upon whether the server has encryption available and enabled, the server responds with an ENCRYPTION value in the response according to the following table." Rows that can be read reliably: client ENCRYPT_NOT_SUP + server ENCRYPT_NOT_SUP → "ENCRYPT_NOT_SUP"; client ENCRYPT_NOT_SUP + server set to ENCRYPT_ON or ENCRYPT_REQ → "ENCRYPT_REQ (connection terminated)". The other cells cannot be attributed with confidence.
- Applies to 7.1 client: parse
- Test idea: Fake server for a NOT_SUP client: (a) reply NOT_SUP, and login proceeds in plaintext. (b) Reply REQ (0x03) or ON (0x01), and the client must not send LOGIN7 in plaintext. It closes and reports an error (see PRL-013, STM-008).
- Disposition: test

### PRL-013
- Section: 2.2.6.5 (line 4356-4373)
- Quote: "Assuming that the client is capable of encryption, the server requires the client to behave in the following manner." Client ENCRYPT_OFF: server OFF → "Encrypt login packet only"; ON → "Encrypt entire connection"; REQ → "Encrypt entire connection"; NOT_SUP → "No encryption". Client ENCRYPT_ON: server OFF → "Error (connection terminated)"; ON → "Encrypt entire connection"; REQ → "Encrypt entire connection"; NOT_SUP → "Error (connection terminated)".
- Applies to 7.1 client: parse (only if the client sends OFF or ON). A TLS-less client sending ENCRYPT_OFF will be asked to encrypt the login packet when the server answers OFF, so it cannot honour that. This is why a TLS-less client should send NOT_SUP.
- Test idea: If the client sends 0x00 and the fake server replies 0x00, the client must TLS-wrap LOGIN7. A client that cannot do so must error out, not send a plaintext login. Flag it as a conformance failure if the client sends OFF without TLS support.
- Note: tested through PRL-010: the client must announce ENCRYPT_NOT_SUP, so the "encrypt login packet only" row never arises.
- Disposition: test

### PRL-014
- Section: 2.2.6.5 (line 4375-4389)
- Quote: "If client and server negotiate to enable encryption ..., an SSL handshake takes place immediately after the initial PRELOGIN/table response message exchange. ... The SSL payloads MUST be transported as data in TDS packets with the message type set to 0x12 in the packet header. ... For TDS versions earlier than TDS 7.2, the server SHOULD send the SSL handshake payloads as data in a table response message (0x04). For TDS 7.2, TDS 7.3, and TDS 7.4, the server SHOULD send the SSL handshake payloads as data in a PRELOGIN message. Upon successful completion of the SSL handshake, the client will proceed to send the LOGIN7 stream to the server to initiate authentication."
- Applies to 7.1 client: both if TLS is supported. A 7.1 client must accept server handshake payloads in **0x04** packets. Not applicable to tdslite without TLS.
- Test idea: TLS-capable build only: the fake server sends ServerHello in a type-0x04 packet, and the client continues the handshake.
- Disposition: n/a: optional feature tdslite does not implement: TDS 7.x encryption (TLS inside PRELOGIN)

### PRL-015
- Section: 2.2.6.5 Notes (line 4276-4281)
- Quote: "In TDS 7.x, if encryption is agreed upon during pre-login, SSL negotiation between client and server happens immediately after the PRELOGIN packet. Then login proceeds." / "In TDS 7.x, a PRELOGIN message wrapping the SSL_PAYLOAD will occur only after the initial PRELOGIN message containing the PRELOGIN_OPTION and PL_OPTION_DATA information is sent."
- Applies to 7.1 client: emit (ordering)
- Test idea: The client's first message is always an option-table PRELOGIN, never raw TLS (0x16 first payload byte) in 7.x mode.
- Disposition: test

### PRL-016
- Section: 2.2.6.5 (line 4287-4288)
- Quote: "In TDS 8.0, because the TLS session is already established, the encryption value that is sent by the client is ignored."
- Applies to 7.1 client: not-7.1 (8.0)
- Test idea: N/A.
- Disposition: n/a: not in TDS 7.1 (TDS 8.0)

### PRL-017
- Section: 2.2.6.5 (line 4153-4154, 4235)
- Quote: "INSTOPT 0x02 PL_OPTION_DATA = B_INSTVALIDITY" / "B_INSTVALIDITY = *BYTE %x00 ; name of the instance of the database server that supports SQL or just %x00" (ABNF garbled; reconstructed)
- Applies to 7.1 client: both
- Test idea: The INSTOPT data is an MBCS string ending in 0x00. With no instance, length == 1 and data == `00` (example 4.1).
- Disposition: test

### PRL-018
- Section: 2.2.6.5 Instance Name (line 4393-4400) + <35>
- Quote: "If available, the client SHOULD send the server the name of the instance to which it is connecting as a NULL-terminated multi-byte character set (MBCS) string in the INSTOPT option. If the string is empty or is case-insensitively equal ... to either the server's instance name or "MSSQLServer", the server SHOULD return an INSTOPT containing a byte with the value 0 ... Otherwise, the server SHOULD return an INSTOPT containing a byte with the value of 1. The client SHOULD use the INSTOPT value from the server's PRELOGIN response for verification purposes and SHOULD terminate the connection if the INSTOPT option has the value 1."
- Applies to 7.1 client: both
- Test idea: Fake server replies INSTOPT = `01`. The client should close the connection and report an error rather than send LOGIN7 (SHOULD-level). With INSTOPT = `00`, it proceeds.
- Disposition: test

### PRL-019
- Section: 2.2.6.5 (line 4155-4157, 4237-4239)
- Quote: "THREADID 0x03 PL_OPTION_DATA = UL_THREADID" / "UL_THREADID = ULONG ; client application thread id used for debugging purposes" / "This value SHOULD be empty when being sent from the server to the client."
- Applies to 7.1 client: emit (optional; 4 bytes); parse (server sends length 0)
- Test idea: If present in the client PRELOGIN, length == 4 (example `B8 0D 00 00`; byte order not specified). Fake server: send THREADID with length 0, and also with length 4, and check the client accepts both.
- Disposition: test

### PRL-020
- Section: 2.2.6.5 (line 4157-4159, 4248-4251) + 3.2.4 (line 7661-7662)
- Quote: "MARS 0x04 PL_OPTION_DATA = B_MARS 0x00 = Off 0x01 = On" / "B_MARS = BYTE ; sender requests MARS support" / 3.2.4: "If there is upper-layer request MARS support, it MUST set the B_MARS byte in the PRELOGIN message to 0x01."
- Applies to 7.1 client: emit. A 7.1 client cannot use MARS: MARS needs SMP [MC-SMP], and this section does not mark a version. MARS is a SQL Server 2005 / TDS 7.2 feature (outside knowledge, not stated in scope). So send 0x00 or omit the option.
- Test idea: If MARS is present, the data == `00`. Fake server: reply MARS = `01` anyway, and the client must not start SMP framing. Packets after PRELOGIN still start with a TDS header, not SMP 0x53.
- Disposition: test

### PRL-021
- Section: 2.2.6.5 (line 4161-4171, 4252)
- Quote: "TRACEID 0x05 PL_OPTION_DATA = GUID_CONNID ACTIVITYID" / "GUID_CONNID = 16BYTE ; client application trace id" / "GUID_ActivityID = 16BYTE" / "ActivitySequence = ULONG" / "ACTIVITYID = GUID_ActivityID ActivitySequence" (the "introduced in TDS 7.4" comments fall on the ActivityID components)
- Applies to 7.1 client: not-7.1. ACTIVITYID is 7.4, and TRACEID's data requires it (36 bytes total). Outside knowledge: TRACEID was added with SQL Server 2012.
- Test idea: The client PRELOGIN contains no token 0x05. The fake server ignores it if present.
- Disposition: n/a: not in TDS 7.1 (TRACEID data includes ACTIVITYID, introduced in TDS 7.4)

### PRL-022
- Section: 2.2.6.5 (line 4173-4176, 4254-4255, 4402-4415) + <32>
- Quote: "FEDAUTHREQUIRED 0x06 Introduced in TDS 7.4. PL_OPTION_DATA = B_FEDAUTHREQUIRED" / "If the client's PRELOGIN request message contains the FEDAUTHREQUIRED option, the client MUST specify 0x01 as the B_FEDAUTHREQUIRED value. If the server supports the FEDAUTHREQUIRED option, the server MUST respond with a FEDAUTHREQUIRED option that has either 0x00 or 0x01"
- Applies to 7.1 client: not-7.1 (7.4)
- Test idea: The client never sends token 0x06. Fake server: include an unknown or 7.4 option (0x06, 0x07) in the response, and the client skips it.
- Note: tested as "the client does not send it" and "the client skips it in a response".
- Disposition: test

### PRL-023
- Section: 2.2.6.5 (line 4184, 4257-4264)
- Quote: "NONCEOPT 0x07 Introduced in TDS 7.4. PL_OPTION_DATA = NONCE" / "NONCE = 32BYTE" / "The client MUST send this option if it expects to be able to use federated authentication with Live ID Compact Token ... If the server understands the NONCEOPT option and the client sends the option, the server MUST respond with its own NONCEOPT." (the description is printed next to TERMINATOR in the extract)
- Applies to 7.1 client: not-7.1 (7.4)
- Test idea: The client never sends token 0x07.
- Note: tested as "the client does not send it".
- Disposition: test

### PRL-024
- Section: 2.2.6.5 (line 4185-4186, 4260, 4266)
- Quote: "TERMINATOR = %xFF ; signals end of PRELOGIN message" / "TERMINATOR 0xFF ... Termination token."
- Applies to 7.1 client: both
- Test idea: See PRL-006.
- Disposition: test

### PRL-025 (robustness, derived)
- Section: 2.2.6.5 (line 4206-4209) with 3.2.5 (line 7716-7717)
- Quote: "PRELOGIN = (*PRELOGIN_OPTION *PL_OPTION_DATA) / SSL_PAYLOAD" + "Whenever a TDS client receives a structurally invalid TDS message, it MUST close the underlying transport connection, indicate an error to the upper layer, and enter the "Final State" state."
- Applies to 7.1 client: parse
- Test idea: Fake server PRELOGIN responses where (a) an option offset+length runs past the payload end, (b) the 0xFF terminator is missing, (c) VERSION length < 6, or (d) ENCRYPTION length 0. Each time the client closes the socket and reports an error without hanging or reading out of bounds.
- Disposition: test

## LOGINACK (2.2.7.14)

### TOK-LACK-001
- Section: 2.2.7.14 (line 6694)
- Quote: "The token value is 0xAD." / "TokenType = BYTE Length = USHORT Interface = BYTE TDSVersion = DWORD ProgName = B_VARCHAR MajorVer = BYTE MinorVer = BYTE BuildNumHi = BYTE BuildNumLow = BYTE ProgVersion = MajorVer MinorVer BuildNumHi BuildNumLow"
- Applies to 7.1 client: parse (the layout is the same in all 7.x versions)
- Test idea: `AD 36 00 01 71 00 00 01 16 <44 bytes> 00 00 00 00` → success. ProgName = "Microsoft SQL Server" + 2 NUL chars (strip trailing NULs). Version 0.0.0.0.
- Disposition: test

### TOK-LACK-002
- Section: 2.2.7.14 (line 6737)
- Quote: "Length: The total length, in bytes, of the following fields: Interface, TDSVersion, ProgName, and ProgVersion."
- Applies to 7.1 client: parse
- Test idea: Length = 1 + 4 + (1 + 2·n) + 4. The client verifies it, or uses it to skip, and errors on mismatch.
- Disposition: test

### TOK-LACK-003
- Section: 2.2.7.14 (line 6740)
- Quote: "Interface: The type of interface with which the server will accept client requests: 0: SQL_DFLT (server confirms that whatever is sent by the client is acceptable. If the client requested SQL_DFLT, SQL_TSQL will be used). 1: SQL_TSQL (TSQL is accepted)."
- Applies to 7.1 client: parse
- Test idea: Interface 0x00 and 0x01 are both accepted.
- Garbled: the parameter table shifts every description down one row. The Length text is printed next to "Interface", and the Interface text next to "TDSVersion". The mapping above is reconstructed.
- Disposition: test

### TOK-LACK-004
- Section: 2.2.7.14 (line 6745); Appendix <63> (line 14068)
- Quote: "TDSVersion: The TDS version being used by the server.<63>" / <63>: "The following table shows the values in network transfer format." Client to server: 0x00000070, 0x00000071, 0x01000071, 0x02000972, 0x03000A73, 0x03000B73, 0x04000074. Server to client: 0x07000000, 0x07010000, 0x71000001, 0x72090002, 0x730A0003, 0x730B0003, 0x74000004.
- Applies to 7.1 client: parse. **Garbled:** the SQL Server version column is misaligned. By row order (cross-checked against the <1> table at line 13708: 7.0, 7.1, 7.1 Revision 1, 7.2, 7.3.A, 7.3.B, 7.4 against SQL Server 7.0, 2000, 2000 SP1, 2005, 2008, 2008 R2, 2012+), the rows are: TDS 7.0 = `07 00 00 00`; TDS 7.1 = `07 01 00 00`; **TDS 7.1 Revision 1 = LOGIN7 wire `01 00 00 71`, LOGINACK wire `71 00 00 01`**; TDS 7.2 = `72 09 00 02` (as in example 4.4). So the LOGINACK TDSVersion bytes appear "big-endian" relative to the LOGIN7 LE DWORD.
- Test idea: A LOGINACK with TDSVersion bytes `71 00 00 01` → negotiated 7.1 Rev 1. `07 01 00 00` (SQL 2000 RTM) → negotiated 7.1, which the client should accept with the same 7.1 layouts. `72 09 00 02` → the server claims 7.2; the client must either switch to 7.2 layouts or refuse. The spec doesn't specify downgrade handling in these sections, so mark this open.
- Note: a LOGINACK with a version higher than the client asked for (e.g. `72 09 00 02`) breaks the server's MUST in LGN-008; the spec states no client reaction, so it is not tested. tdslite accepts any version and keeps the 7.1 layouts.
- Disposition: test

### TOK-LACK-005
- Section: 2.2.7.14 (line 6747–6755)
- Quote: "ProgName: The name of the server." / "MajorVer: The major version number (0-255)." / "MinorVer: The minor version number (0-255)." / "BuildNumHi: The high byte of the build number (0-255)." / "BuildNumLow: The low byte of the build number (0-255)."
- Applies to 7.1 client: parse
- Test idea: ProgVersion `08 00 07 D0` → 8.0 build 2000 (0x07D0).
- Note: tdslite does not expose ProgName/ProgVersion to the application; the test checks they are parsed (the token after LOGINACK is still found).
- Disposition: test

### TOK-LACK-006
- Section: 2.2.6.8/2.2.7.22 context (line 4708)
- Quote: "The server completes the SSPI validation and returns the last SPNEGO security token as an SSPI token within a LOGINACK token."
- Applies to 7.1 client: parse only if integrated auth is implemented (otherwise N/A)
- Test idea: N/A for SQL-auth-only clients.
- Disposition: n/a: optional feature tdslite does not implement: integrated authentication (SSPI)
