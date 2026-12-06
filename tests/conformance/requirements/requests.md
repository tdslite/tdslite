# Requirements: requests

Extracted from [MS-TDS] rev 33.0 (`extras/docs/ms-tds-r33.0.pdf`). Each entry ends with a
`Disposition` line, checked by `tools/coverage.py`:

- `test`: one or more tests cite this ID in `TDS_SPEC` (deviations included).
- `n/a: <reason>`: does not bind tdslite as a TDS 7.1 client (not in 7.1, server-only,
  feature tdslite does not implement). Say which.
- `untestable: <reason>`: binds the client but cannot be observed through the harness.

### TRN-001
- Section: 2.1 (line 952)
- Quote: "TDS only presumes a reliable transport that guarantees in-sequence delivery of data."
- Applies to 7.1 client: both
- Test idea: the fake server sends one response split into many 1-byte TCP writes. The client must reassemble it and parse it the same way as a response sent in one write.
- Disposition: test

### TRN-002
- Section: 2.1 (lines 956-958)
- Quote: "If a message-oriented transport is used, any TDS packet sent from a TDS client to a TDS server MUST be contained within a single transport data unit."
- Applies to 7.1 client: emit (only on message-oriented transports such as named pipes in message mode; TCP is stream-oriented)
- Test idea: N/A over TCP. Over a message transport, check that each read on the server side contains exactly one TDS packet.
- Disposition: test

### TRN-003
- Section: 2.1 (lines 966-967, note <3> line 13770)
- Quote: "A reliable transport over the Virtual Interface Architecture (VIA) interface [VIA2002] can be used in only TDS 7.0, TDS 7.1, TDS 7.2, and TDS 7.3."
- Applies to 7.1 client: both (informational; VIA is allowed in 7.1 but obsolete)
- Test idea: none (not testable over TCP).
- Disposition: n/a: informative (VIA transport; tdslite runs over TCP, optionally TLS)

### TRN-004
- Section: 2.1 (lines 976-982)
- Quote: "Transport Layer Security (TLS)/Secure Socket Layer (SSL) ... in case TLS/SSL encryption is negotiated in TDS 7.x." / "Session Multiplex Protocol (SMP) [MC-SMP], in case the Multiple Active Result Sets (MARS) feature [MSDN-MARS] is requested."
- Applies to 7.1 client: TLS: both (optional). SMP/MARS: not-7.1 (MARS came with SQL Server 2005 / TDS 7.2. The MARS PRELOGIN option and the Transaction Descriptor header are 7.2.)
- Test idea: check that the client never sends SMP headers (first byte 0x53) and never requests MARS in PRELOGIN while claiming 7.1.


- Disposition: test

### AHD-001
- Section: 2.2.5.3 (lines 1906-1909)
- Quote: "Message streams can be preceded by a variable number of headers as specified by the ALL_HEADERS rule. The ALL_HEADERS rule, Query Notifications (section 2.2.5.3.1), and Transaction Descriptor (section 2.2.5.3.2) were introduced in TDS 7.2. Trace Activity (section 2.2.5.3.3) was introduced in TDS 7.4."
- Applies to 7.1 client: not-7.1 (ALL_HEADERS is introduced in TDS 7.2). KEY 7.1 DIFFERENCE: a 7.1 SQLBatch payload is the bare UNICODESTREAM. A 7.1 RPCRequest starts directly with ProcName/ProcID, and a 7.1 TM request starts directly with RequestType. None of them carry a TotalLength DWORD prefix.
- Test idea: capture "SELECT 1" in a 7.1 session. The payload must be exactly `53 00 45 00 4C 00 45 00 43 00 54 00 20 00 31 00` (16 bytes), not `16 00 00 00 12 00 00 00 02 00 ...`.
- Disposition: test

### AHD-002
- Section: 2.2.5.3 (lines 1914-1930)
- Quote: "Stream headers MUST be present only in the first packet of requests that span more than one packet. The ALL_HEADERS rule applies only to the three client request types defined in the table below and MUST NOT be included for other request types. ... Transaction Descriptor 0x00 02 Required Required Required"
- Applies to 7.1 client: not-7.1 (the table, including "Required", applies only in 7.2 and later)
- Test idea: as in AHD-001. Also check that the second packet of a multi-packet RPC carries no header.
- Disposition: test

### AHD-003
- Section: 2.2.5.3.1 (lines 1953-1976; note <11>)
- Quote: "This packet data stream header allows the client to specify that a notification is to be supplied on the results of the request." / <11>: "Query notifications is not supported by SQL Server 7.0 and SQL Server 2000."
- Applies to 7.1 client: not-7.1
- Test idea: none.
- Disposition: n/a: not in TDS 7.1 (introduced in 7.2; note <11>: not supported by SQL Server 2000)

### AHD-004
- Section: 2.2.5.3.2 (lines 1996-1998)
- Quote: "The TransactionDescriptor MUST be 0, and OutstandingRequestCount MUST be 1 if the connection is operating in AutoCommit mode."
- Applies to 7.1 client: not-7.1 (Transaction Descriptor header introduced in TDS 7.2). Note: ENVCHANGE begin-transaction values may still be received in 7.1 (2.2.7.9, outside this range).
- Test idea: none in 7.1.
- Disposition: n/a: not in TDS 7.1 (Transaction Descriptor header introduced in 7.2)

### AHD-005
- Section: 2.2.5.3.3 (lines 2029-2031)
- Quote: "A client MUST NOT send a Trace Activity header when the negotiated TDS major version is less than 7.4."
- Applies to 7.1 client: emit (as a prohibition: never send it)
- Test idea: covered by AHD-001 (no headers at all).


- Disposition: test

### TVP-001
- Section: 2.2.5.5.5 (lines 2600-2602) and all of 2.2.5.5.5.x (lines 2593-2929)
- Quote: "TVPs MUST be sent only by a TDS client that reports itself as a TDS major version 7.3 or later. If a client reporting itself as older than TDS 7.3 attempts to send a TVP, the server MUST reject the request with a TDS protocol error."
- Applies to 7.1 client: not-7.1 (emit prohibition). TVPTYPE 0xF3, TVP_ROW_TOKEN 0x01, TVP_END_TOKEN 0x00, TVP_ORDER_UNIQUE 0x10 and TVP_COLUMN_ORDERING 0x11 are all irrelevant to 7.1.
- Test idea: the client never emits type 0xF3 in an RPC.


- Disposition: test

### BLK-001
- Section: 2.2.6.1 (line 3107-3112)
- Quote: "The format is a COLMETADATA token (section 2.2.7.4) describing the data being sent, followed by multiple ROW tokens (section 2.2.7.20), ending with a DONE token (section 2.2.7.6)." / "Packet header type is 0x07."
- Applies to 7.1 client: emit (only if bulk load is implemented; tdslite does not implement it)
- Test idea: N/A unless bulk load is added. Then check that the client sends type 0x07 with COLMETADATA, ROWs and DONE after an `INSERT BULK` batch.
- Disposition: untestable: tdslite offers no bulk load API, so no such message reaches the wire to check. The missing support is deviation DEV-UPPER-EVENTS (test sequencing.bulk_load_and_transaction_manager_requests)

### BLK-002
- Section: 2.2.6.1 (line 3120-3121)
- Quote: "The client MUST have previously notified the server where this data is to be inserted."
- Applies to 7.1 client: emit (bulk only)
- Test idea: N/A (the client must send a 0x07 message only after an INSERT BULK SQLBatch).
- Disposition: untestable: tdslite offers no bulk load API, so no such message reaches the wire to check. The missing support is deviation DEV-UPPER-EVENTS (test sequencing.bulk_load_and_transaction_manager_requests)

### BLK-003
- Section: 2.2.6.1 (line 3140-3145)
- Quote: "for INSERT BULK operations, XMLTYPE is to be sent as NVARCHAR(N) or NVARCHAR(MAX) data type. ... INSERT BULK operations for data type UDTTYPE is not supported. ... INSERT BULK operations do not support type specifications of DECIMALTYPE and NUMERICTYPE. To insert these data types, use DECIMALNTYPE and NUMERICNTYPE."
- Applies to 7.1 client: emit (bulk only). XML and UDT are 7.2 types anyway.
- Test idea: N/A.
- Disposition: untestable: tdslite offers no bulk load API, so no such message reaches the wire to check. The missing support is deviation DEV-UPPER-EVENTS (test sequencing.bulk_load_and_transaction_manager_requests)

### BLK-004
- Section: 2.2.6.2 (line 3159-3171)
- Quote: "Packet header type 0x07. ... The client MUST have previously issued an "UPDATETEXT BULK" or "WRITETEXT BULK" T-SQL statement to the server." "BulkData = L_VARBYTE"
- Applies to 7.1 client: emit (bulk only)
- Test idea: N/A.
- Disposition: untestable: tdslite offers no bulk load API, so no such message reaches the wire to check. The missing support is deviation DEV-UPPER-EVENTS (test sequencing.bulk_load_and_transaction_manager_requests)

### RPC-001
- Section: 2.2.6.6 (line 4434-4438) + 2.2.1.6 (line 1075-1080)
- Quote: "Packet header type 0x03." / "Each RPC MUST be contained within a separate message and not mixed with other SQL statements." / 2.2.1.6: "RPCs MUST be in a separate TDS message and not intermixed with SQL statements. There can be several RPCs in one message."
- Applies to 7.1 client: emit
- Test idea: An RPC call produces a message with packet type 0x03 only. No SQL text is appended in the same message.
- Disposition: test

### RPC-002
- Section: 2.2.6.6 (line 4444-4452; ABNF garbled) + 4564-4569
- Quote: "ProcID = USHORT", "ProcIDSwitch = %xFF %xFF", "ProcName = US_VARCHAR", "NameLenProcID = ProcName / (ProcIDSwitch ProcID)" / "If the first USHORT contains 0xFFFF the following USHORT contains the PROCID. Otherwise, NameLenProcID contains the parameter name length and parameter name." (this description is printed under OptionFlags in the extract but belongs to NameLenProcID)
- Applies to 7.1 client: emit
- Test idea: Call by name "foo3": the bytes are `04 00 66 00 6F 00 6F 00 33 00` (example 4.8). Call sp_executesql by id: the bytes are `FF FF 0A 00`.
- Disposition: test

### RPC-003
- Section: 2.2.6.6 (line 4566)
- Quote: "NameLenProcID: The procedure name length (within US_VARCHAR), which MUST be no more than 1046 bytes."
- Applies to 7.1 client: emit
- Test idea: tdslite only calls procedures by ProcID (NameLenProcID = 0xFFFF), so the limit never applies; the test checks that the by-name form is never used. If calling by name is added: a 524-character name (1048 bytes) must be rejected client-side, 523 characters accepted. The spec says "bytes", but US_VARCHAR length is in characters (line 1792); see Garbled section.
- Disposition: test

### RPC-004
- Section: 2.2.6.6 (line 4538-4562)
- Quote: "ProcID: The number identifying the special stored procedure to be executed. The valid numbers with associated special stored procedure are as follows: Sp_Cursor = 1 Sp_CursorOpen = 2 Sp_CursorPrepare = 3 Sp_CursorExecute = 4 Sp_CursorPrepExec = 5 Sp_CursorUnprepare = 6 Sp_CursorFetch = 7 Sp_CursorOption = 8 Sp_CursorClose = 9 Sp_ExecuteSql = 10 Sp_Prepare = 11 Sp_Execute = 12 Sp_PrepExec = 13 Sp_PrepExecRpc = 14 Sp_Unprepare = 15"
- Applies to 7.1 client: emit (no version marking; all valid for 7.1 as far as the spec says)
- Test idea: For each ProcID the client exposes, check the little-endian USHORT after FF FF matches the table (sp_executesql → `0A 00`, sp_prepare → `0B 00`, sp_execute → `0C 00`, sp_unprepare → `0F 00`).
- Disposition: test

### RPC-005
- Section: 2.2.6.6 (line 4454-4460, 4571-4579)
- Quote: "OptionFlags = fWithRecomp fNoMetaData fReuseMetaData 13FRESERVEDBIT" / "Bit flags in least significant bit order: fWithRecomp: 1 if RPC is sent with the "with recompile" option. fNoMetaData: The server sends NoMetaData only if fNoMetaData is set to 1 in the request (see COLMETADATA, section 2.2.7.4).<36> fReuseMetaData: 1 if the metadata has not changed from the previous call and the server SHOULD reuse its cached metadata (the metadata MUST still be sent)."
- Applies to 7.1 client: emit. OptionFlags is a 16-bit field (3 bits + 13 reserved), little-endian; example 4.8 has `00 00`. The reserved bits 3-15 must be 0.
- Test idea: Default RPC: the two bytes after the name are `00 00`. If "with recompile" is exposed, the bytes are `01 00`.
- Disposition: test

### RPC-006
- Section: 2.2.6.6 (line 4575-4576) + <36>
- Quote: "fNoMetaData: The server sends NoMetaData only if fNoMetaData is set to 1 in the request" / <36> "The fNoMetaData flag is supported only by SQL Server 7.0, SQL Server 2000, SQL Server 2005, SQL Server 2008, SQL Server 2008 R2, SQL Server 2012, and SQL Server 2014."
- Applies to 7.1 client: both. If the client never sets fNoMetaData, it should never see the NoMetaData COLMETADATA (0xFFFF count).
- Test idea: Fake server: reply COLMETADATA with count 0xFFFF to an RPC sent with fNoMetaData = 0. Record the client behaviour (robustness: it should error, not misparse).
- Disposition: test

### RPC-007
- Section: 2.2.6.6 (line 4462-4469, 4581-4589; ABNF garbled)
- Quote: "StatusFlags = fByRefValue fDefaultValue 1FRESERVEDBIT fEncrypted 4FRESERVEDBIT" / "Bit flags in least significant bit order: fByRefValue: 1 if the parameter is passed by reference (OUTPUT parameter) or 0 if parameter is passed by value. fDefaultValue: 1 if the parameter being passed is to be the default value. fEncrypted: 1 if the parameter that is being passed is encrypted. This flag is valid only when the column encryption feature is negotiated by client and server and is turned on."
- Applies to 7.1 client: emit. Bit 0 = fByRefValue (0x01) and bit 1 = fDefaultValue (0x02) apply. Bit 3 = fEncrypted (0x08) is not-7.1, because column encryption is a 7.4 FeatureExt. Bits 2 and 4-7 are reserved = 0.
- Test idea: An output parameter has status byte `01`. Input `00`. Default `02` (example 4.8). Never `08`.
- Disposition: test

### RPC-008
- Section: 2.2.6.6 (line 4471-4475, 4591-4592)
- Quote: "ParamMetaData = B_VARCHAR StatusFlags (TYPE_INFO / TVP_TYPE_INFO) ; (TVP_TYPE_INFO introduced in TDS 7.3)" / "ParamLenData = TYPE_VARBYTE" / "ParameterData: The parameter name length and parameter name (within B_VARCHAR), the TYPE_INFO of the RPC data, and the type-dependent data for the RPC (within TYPE_VARBYTE)."
- Applies to 7.1 client: emit (TYPE_INFO only; TVP_TYPE_INFO is not-7.1 (7.3))
- Test idea: Parameter "@p1" INT value 5: the bytes are `03 40 00 70 00 31 00 | 00 | 26 04 | 04 05 00 00 00`. The B_VARCHAR length counts characters (3), not bytes. A nameless parameter has the byte `00` (example 4.8).
- Disposition: test

### RPC-009
- Section: 2.2.6.6 (line 4523-4524)
- Quote: "The length for the instance value of UDTs is specified as a ULONGLONG. Also, ParameterData is repeated once for each parameter in the request."
- Applies to 7.1 client: emit (repetition). The UDT clause is not-7.1 (UDT is a 7.2 type).
- Test idea: Two parameters produce two consecutive ParameterData blocks, and there is no count field.
- Disposition: test

### RPC-010
- Section: 2.2.6.6 (line 4525-4526)
- Quote: "A StatusFlags of fDefaultValue bit MUST be zero for TVP_TYPE_INFO. fByRefValue MUST be zero for TVP_TYPE_INFO."
- Applies to 7.1 client: not-7.1 (TVP is 7.3)
- Test idea: N/A.
- Disposition: test

### RPC-011
- Section: 2.2.6.6 (line 4477-4512, 4594-4640)
- Quote: "EncryptionAlgo = BYTE ; (introduced in TDS 7.4) ... ParamCipherInfo ... These fields MUST be sent only when fEncrypted is set to 1." / "EnclavePackage = L_VARBYTE ; (introduced in TDS 7.4)"
- Applies to 7.1 client: not-7.1 (7.4, Always Encrypted)
- Test idea: Negative: no ParamCipherInfo and no EnclavePackage bytes between OptionFlags and the first ParameterData.
- Disposition: test

### RPC-012
- Section: 2.2.6.6 (line 4515-4521)
- Quote: "BatchFlag = %x80 / %xFF ; (changed to %xFF in TDS 7.2)" / "NoExecFlag = %xFE ; (introduced in TDS 7.2)" / "RPCReqBatch = NameLenProcID OptionFlags *EnclavePackage *ParameterData"
- Applies to 7.1 client: emit. **For 7.1 the batch separator is 0x80.** 0xFF is 7.2+, and NoExecFlag 0xFE is not-7.1.
- Test idea: When the client batches two RPCs in one message, the byte between them == 0x80, not 0xFF or 0xFE.
- Disposition: test

### RPC-013
- Section: 2.2.6.6 (line 4529-4534)
- Quote: "RPCRequest = ALL_HEADERS RPCReqBatch *((BatchFlag / NoExecFlag) RPCReqBatch) [BatchFlag / NoExecFlag]" / "Note that RPCReqBatch is repeated once for each RPC in the batch."
- Applies to 7.1 client: emit **without ALL_HEADERS**. 2.2.5.3 (line 1907-1908) says: "The ALL_HEADERS rule, Query Notifications (section 2.2.5.3.1), and Transaction Descriptor (section 2.2.5.3.2) were introduced in TDS 7.2." The RPCRequest ABNF itself does not mark ALL_HEADERS as conditional; see Garbled/ambiguous.
- Test idea: In a 7.1 RPC packet, payload byte 0 starts NameLenProcID directly (`FF FF` or the name length), not a DWORD TotalLength such as `16 00 00 00` (which example 4.8, a 7.2+ request, contains).
- Disposition: test

### RPC-014
- Section: 2.2.6.6 (line 4642-4646)
- Quote: "BatchFlag: Distinguishes the start of the next RPC from another parameter within the current RPC. If the version of TDS in use supports these flags, either the BatchFlag element or the NoExecFlag element MUST be present when another RPC request is in the current batch. BatchFlag SHOULD NOT be sent after the last RPCReqBatch. If BatchFlag is received after the last RPCReqBatch is received, the server MUST ignore it."
- Applies to 7.1 client: emit
- Test idea: Single RPC: the message ends right after the last ParameterData, with no trailing 0x80.
- Disposition: test

### RPC-015
- Section: 2.2.6.6 (line 4648-4653)
- Quote: "NoExecFlag: Indicates that the preceding RPC will not be executed. ... an error message will be returned, followed by the DONEPROC marking that the RPC in the batch has finished, and then execution proceeds to the next RPC in the batch."
- Applies to 7.1 client: not-7.1 (7.2)
- Test idea: N/A.
- Disposition: test

### RPC-016 (server-reply shape, for fake server)
- Section: 2.2.6.6 (line 4648-4653) / 4.9 (not in scope)
- Quote: "followed by the DONEPROC marking that the RPC in the batch has finished"
- Applies to 7.1 client: parse
- Test idea: The fake server replies to an RPC with a result set, DONEINPROC, RETURNSTATUS (0x79) and DONEPROC (0xFE). The client delivers the rows and the row count. RETURNVALUE (0xAC) only follows OUTPUT parameters, which tdslite does not send; its parsing is TOK-RV-* (deviation DEV-RETURNVALUE). The spec does not require an API that exposes the return status.


- Disposition: test

### BAT-001
- Section: 2.2.6.7 (line 4663) + 2.2.1.4 (line 1051-1055)
- Quote: "Packet header type 0x01." / 2.2.1.4: "To send a SQL statement or a batch of SQL statements, the SQL batch, represented by a Unicode string, is copied into the data section of a TDS packet and then sent to the database server that supports SQL. A SQL batch can span more than one TDS packet."
- Applies to 7.1 client: emit
- Test idea: Execute "select 1": packet type 0x01, status 0x01, payload = UCS-2LE `73 00 65 00 ...`.
- Disposition: test

### BAT-002
- Section: 2.2.6.7 (line 4667, 4677-4679)
- Quote: "SQLText = UNICODESTREAM" / "SQLBatch = ALL_HEADERS *EnclavePackage SQLText"
- Applies to 7.1 client: emit as **SQLText only**. ALL_HEADERS is 7.2 (2.2.5.3, line 1907-1908) and EnclavePackage is 7.4.
- Test idea: In a 7.1 batch, the payload begins with the first UTF-16 code unit of the SQL text. Example 4.6 (7.2+) instead begins with `16 00 00 00 12 00 00 00 02 00 ...`.
- Disposition: test

### BAT-003
- Section: 2.2.5.2.1 (line 1776) referenced by 2.2.6.7
- Quote: "UNICODESTREAM = *(2BYTE)" ("The number of bytes within the data stream is defined in the packet header")
- Applies to 7.1 client: emit. There is no length prefix and no terminator; the length comes from the packet header(s).
- Test idea: Packet Length − 8 == 2 × number of UTF-16 code units, with no trailing NUL.
- Disposition: test

### BAT-004
- Section: 2.2.1.4 (line 1054-1055) / 2.2.5.3 (line 1915)
- Quote: "A SQL batch can span more than one TDS packet." / "Stream headers MUST be present only in the first packet of requests that span more than one packet."
- Applies to 7.1 client: emit (multi-packet). The ALL_HEADERS clause is not-7.1.
- Test idea: Send a batch larger than the packet size. Expect several 0x01 packets: all but the last have status 0x00, the last has status 0x01, and the reassembled payload equals the UTF-16 text with no stream header in any packet. (Correction: "non-final packets are full size" is a MUST only from TDS 7.3 (2.2.3.1.3), and the PacketID increment is checked on every packet by the fake server, deviation DEV-PACKETID.)
- Disposition: test

### BAT-005 (out-of-scope note)
- Section: 2.2.5.3 (line 1994-1996)
- Quote: "The TransactionDescriptor MUST be 0, and OutstandingRequestCount MUST be 1 if the connection is operating in AutoCommit mode."
- Applies to 7.1 client: not-7.1 (ALL_HEADERS is 7.2+). Example 4.6/4.8 bytes (`00 00 00 00 00 00 00 01` / `00 00 00 00`) appear to contradict this rule. Noted for completeness.
- Test idea: N/A for 7.1.


- Disposition: n/a: not in TDS 7.1 (ALL_HEADERS introduced in 7.2)

### AHD-006
- Section: 2.2.5.3 (lines 1914-1918)
- Quote: "The ALL_HEADERS rule applies only to the three client request types defined in the table below and MUST NOT be included for other request types. For the applicable request types, each header MUST appear at most once in the stream or packet's ALL_HEADERS field."
- Applies to 7.1 client: emit (as a prohibition). A 7.1 client sends no ALL_HEADERS for any request type, so both rules hold when none is sent.
- Test idea: SQLBatch and RPC payloads start with their own first field; no TotalLength/HeaderLength/HeaderType block anywhere.
- Disposition: test

### RPC-017
- Section: 2.2.6.6 (line 4577-4579)
- Quote: "fReuseMetaData: 1 if the metadata has not changed from the previous call and the server SHOULD reuse its cached metadata (the metadata MUST still be sent)."
- Applies to 7.1 client: emit. A client that does not cache server metadata leaves the bit 0.
- Test idea: OptionFlags bit 2 (0x0004) is 0 on every RPC.
- Disposition: test

### RPC-018 (derived)
- Section: 2.2.6.6 ParameterData (line 4591-4592), 2.2.5.6, 2.2.5.2.3, 2.2.5.4.4
- Quote: "ParameterData: The parameter name length and parameter name (within B_VARCHAR), the TYPE_INFO of the RPC data, and the type-dependent data for the RPC (within TYPE_VARBYTE)." / TYPE_INFO USHORTLEN "the maximum length"; 2.2.5.4.4: BIGVARCHAR/BIGVARBINARY 0-8000, NVARCHAR 0-4000 characters.
- Applies to 7.1 client: emit. Derived requirement: the actual length in TYPE_VARBYTE must not exceed the maximum length in the parameter's TYPE_INFO, and no length beyond 8000 bytes exists in 7.1 (no PLP/(max)). For sp_executesql (ProcID 10) the @params declaration must agree with each value's TYPE_INFO, or the server converts or truncates.
- Test idea: @stmt / @params are NVARCHAR(4000) TYPE_INFO with at most 8000 bytes of data; a 4001-character statement and an 8001-byte value are refused before sending; a value longer than its bound size gets a TYPE_INFO maximum and a declaration that fit it.
- Disposition: test

### TMR-001
- Section: 2.2.6.9 (lines 4730-4750)
- Quote: "Packet header type 0x0E." / "TransMgrReq = ALL_Headers RequestType [RequestPayload]" / "RequestType = USHORT"
- Applies to 7.1 client: emit (only if Transaction Manager requests are implemented). In 7.1 there is no ALL_HEADERS (2.2.5.3), so the payload starts with RequestType.
- Test idea: if TM requests are added: a 0x0E message whose payload starts with the USHORT RequestType.
- Disposition: untestable: tdslite offers no Transaction Manager request API, so no such message reaches the wire to check. The missing support is deviation DEV-UPPER-EVENTS (test sequencing.bulk_load_and_transaction_manager_requests)

### TMR-002
- Section: 2.2.6.9 (lines 4752-4775)
- Quote: "0 = TM_GET_DTC_ADDRESS ... 1 = TM_PROPAGATE_XACT ... 5 = TM_BEGIN_XACT ... 9 = TM_SAVE_XACT ... Request types 5 through 9 were introduced in TDS 7.2."
- Applies to 7.1 client: emit. Only RequestType 0 and 1 exist in 7.1; 5-9 are not-7.1.
- Test idea: if TM requests are added: a 7.1 client sends only RequestType 0 or 1.
- Disposition: untestable: tdslite offers no Transaction Manager request API, so no such message reaches the wire to check. The missing support is deviation DEV-UPPER-EVENTS (test sequencing.bulk_load_and_transaction_manager_requests)

### TMR-003
- Section: 2.2.6.9 (lines 4777-4782)
- Quote: "For RequestType TM_GET_DTC_ADDRESS: The RequestPayload SHOULD be a zero-length US_VARBYTE." / "For RequestType TM_PROPAGATE_XACT: Data contains an opaque buffer used by the server to enlist in a DTC transaction ... RequestPayload = US_VARBYTE"
- Applies to 7.1 client: emit (TM requests only).
- Test idea: if TM requests are added: TM_GET_DTC_ADDRESS carries `00 00`; TM_PROPAGATE_XACT carries a US_VARBYTE.
- Disposition: untestable: tdslite offers no Transaction Manager request API, so no such message reaches the wire to check. The missing support is deviation DEV-UPPER-EVENTS (test sequencing.bulk_load_and_transaction_manager_requests)

### TMR-004
- Section: 2.2.6.9 (lines 4752-4754)
- Quote: "If an unknown Type is specified, the message receiver SHOULD disconnect the connection."
- Applies to 7.1 client: server-only (the client sends TM requests, it does not receive them).
- Test idea: none.
- Disposition: n/a: server-only

### SSPM-001
- Section: 2.2.6.8 (lines 4695-4705)
- Quote: "Packet header type 0x11." / "The initial SSPI data block (the initial SPNEGO security token) is sent from the client to the server in the LOGIN7 message. The server MUST respond with an SSPI token that is the SPNEGO security token response from the server. The client MUST respond with another SSPI message, after calling the SPNEGO interface with the server's response. This continues until completion or an error."
- Applies to 7.1 client: emit/parse, only with integrated authentication (LOGIN7 fIntSecurity = 1).
- Test idea: if integrated authentication is added: after an SSPI token (0xED) in the login response, the client sends a 0x11 message, and never sends 0x11 otherwise.
- Disposition: n/a: optional feature tdslite does not implement: integrated (SSPI) authentication. tdslite logs in with SQL authentication only (fIntSecurity = 0, checked by the login area).

### SSPM-002
- Section: 2.2.6.8 (lines 4708-4716)
- Quote: "SSPIData = BYTESTREAM" / "SSPI = SSPIData" / "SSPIData: The SSPIData length and SSPIData data using US_VARCHAR format."
- Applies to 7.1 client: emit (SSPI only). The grammar (BYTESTREAM, length from the packet header) and the parameter table (US_VARCHAR) disagree.
- Test idea: none unless SSPI is added.
- Disposition: n/a: optional feature tdslite does not implement: integrated (SSPI) authentication
