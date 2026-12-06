# Requirements: sequencing

Extracted from [MS-TDS] rev 33.0 (`extras/docs/ms-tds-r33.0.pdf`). Each entry ends with a
`Disposition` line, checked by `tools/coverage.py`:

- `test`: one or more tests cite this ID in `TDS_SPEC` (deviations included).
- `n/a: <reason>`: does not bind tdslite as a TDS 7.1 client (not in 7.1, server-only,
  feature tdslite does not implement). Say which.
- `untestable: <reason>`: binds the client but cannot be observed through the harness.

### MSG-001
- Section: 2.2 (lines 986-989)
- Quote: "Character data, such as SQL statements, within a TDS message is in Unicode, unless the character data represents the data value of an ASCII data type, such as a non-Unicode data column. A character count within TDS is a count of characters, rather than of bytes, except when that character count is explicitly specified as a byte count."
- Applies to 7.1 client: both
- Test idea: send SQL "SELECT 1". The packet payload must be UTF-16LE (`53 00 45 00 ...`). B_VARCHAR lengths parsed from the server count characters, so a 3-char name occupies 6 bytes.
- Disposition: test

### MSG-002
- Section: 2.2.1.4 (lines 1053-1055)
- Quote: "To send a SQL statement or a batch of SQL statements, the SQL batch, represented by a Unicode string, is copied into the data section of a TDS packet and then sent to the database server that supports SQL. A SQL batch can span more than one TDS packet."
- Applies to 7.1 client: emit
- Test idea: send a batch longer than (packet size - 8). Expect several type-0x01 packets. Only the last has EOM set. Their concatenated payloads equal the UTF-16LE text, with no ALL_HEADERS prefix in 7.1 (see AHD-001).
- Disposition: test

### MSG-003
- Section: 2.2.1.5 (lines 1065-1073)
- Quote: "The client sends the INSERT BULK SQL statement and then sends a COLMETADATA token (section 2.2.7.4) that describes the raw data. Multiple rows of binary data are then sent to the server. The data is not formatted in storage row format but in the format described by the COLMETADATA token."
- Applies to 7.1 client: emit (only if the client implements bulk load)
- Test idea: if supported, check for a type-0x07 message that starts with COLMETADATA (0x81) followed by ROW (0xD1) tokens and DONE.
- Coverage note: DEV-UPPER-EVENTS: no bulk load API
- Disposition: test

### MSG-004
- Section: 2.2.1.6 (lines 1077-1080)
- Quote: "RPCs MUST be in a separate TDS message and not intermixed with SQL statements. There can be several RPCs in one message."
- Applies to 7.1 client: emit
- Test idea: an RPC call produces a type-0x03 message. The client never puts SQL text inside a type-0x03 payload, and never puts an RPC inside a type-0x01 message.
- Disposition: test

### MSG-005
- Section: 2.2.1.7 (lines 1084-1087)
- Quote: "any TDS packet that is currently being sent MUST be finished before sending the Attention message. After the client sends an Attention message, the client MUST read until it receives an Attention acknowledgment."
- Applies to 7.1 client: both
- Test idea: cancel during a long result. The fake server sees a complete type-0x06 packet (8 bytes, EOM) that is not interleaved inside another packet. The fake server then sends more rows, then DONE with status DONE_ATTN (0x0020). The client must discard data until that DONE and must not report the extra rows.
- Coverage note: DEV-ATTENTION: tdslite sends no Attention; on a receive timeout it closes the connection
- Disposition: test

### MSG-006
- Section: 2.2.1.7 (lines 1089-1092)
- Quote: "If a complete request has been sent to the server, sending a cancel requires sending an Attention packet. ... The Attention packet is the only way to interrupt a complete request that has already been sent to the server."
- Applies to 7.1 client: emit
- Test idea: after the request has been sent with EOM, a cancel must produce packet header `06 01 00 08 00 00 xx 00`.
- Coverage note: DEV-ATTENTION: tdslite sends no Attention; on a receive timeout it closes the connection
- Disposition: test

### MSG-007
- Section: 2.2.1.7 (lines 1094-1100)
- Quote: "If a complete request has not been sent to the server, the client MUST send the next packet with both ignore bit (0x02) and EOM bit (0x01) set in the status to cancel the request. ... When the ignore and EOM bits are set, the server does not send an attention acknowledgment, but instead returns a table response with a single DONE token (section 2.2.7.6) that has a status of DONE_ERROR to indicate that the incoming request was ignored."
- Applies to 7.1 client: both (emit the 0x03 status. Parse a DONE with DONE_ERROR (0x0002) as the end of the cancelled request, without waiting for DONE_ATTN.)
- Test idea: abort a multi-packet send midway. The next packet has status 0x03. The fake server replies `FD 02 00 00 00 00 00 00 00`. The client must finish the request and must not hang waiting for an attention ack.
- Disposition: n/a: optional feature tdslite does not implement: cancelling a request while it is being sent (tdslite always sends a request whole; a failed send closes the connection)

### MSG-008
- Section: 2.2.1.8 (line 1105)
- Quote: "The client can request that the connection enlist in a transaction as described in [MSDN-DTC]."
- Applies to 7.1 client: emit (optional; type 14)
- Test idea: if implemented, check for a type-0x0E packet with no ALL_HEADERS prefix in 7.1.
- Coverage note: DEV-UPPER-EVENTS: no Transaction Manager Request API
- Disposition: test

### MSG-009
- Section: 2.2.1.3 / 2.2.2.3 (lines 1039-1049, 1161-1167; notes <4>, <16>, <61>)
- Quote: "When the client indicates in the Login record that federated authentication<4> is to be used ..."
- Applies to 7.1 client: not-7.1 (FEDAUTH is a 7.4 feature extension. FEDAUTHINFO is marked "introduced in TDS 7.4" in 2.2.5.8. Note <4>: "Federated authentication is not supported by SQL Server.")
- Test idea: check that the client never sends type-0x08 packets.
- Disposition: n/a: not in TDS 7.1 (FEDAUTH introduced in 7.4; not supported by SQL Server, note <4>)

---

## 2.2.2 Server messages (client parsing obligations)

### SRV-001
- Section: 2.2.2.1 (lines 1136-1137)
- Quote: "The Pre-Login Response message is a tokenless packet data stream."
- Applies to 7.1 client: parse
- Test idea: the fake server returns a type-0x04 packet whose payload is the raw PRELOGIN option table, not a token. The client must parse it as tokenless.
- Coverage note: DEV-PRELOGIN: no PRELOGIN is sent, so no response is parsed
- Disposition: test

### SRV-002
- Section: 2.2.2.2 (lines 1142-1157)
- Quote: "The Login Response message is a token stream that consists of information about the server's characteristics, optional information and error messages, and finally, a completion message. ... The server can send, as part of the login response, one or more ENVCHANGE token data streams ... A done packet MUST be present as the final part of the login response, and a DONE token data stream is the last thing sent in response to a server login request."
- Applies to 7.1 client: parse
- Test idea: the fake server sends ENVCHANGE(database), ENVCHANGE(language), ENVCHANGE(packet size), INFO, LOGINACK, DONE in one message. The client must treat login as complete only on the final DONE, and must apply the ENVCHANGEs in any order relative to LOGINACK.
- Disposition: test

### SRV-003
- Section: 2.2.2.2 (lines 1148-1149)
- Quote: "If there are any messages in the login response, an ERROR or INFO token data stream is returned from the server to the client."
- Applies to 7.1 client: parse
- Test idea: login rejected. The fake server sends ERROR 18456 followed by DONE with DONE_ERROR. The client reports a login failure that carries the message text.
- Disposition: test

### SRV-004
- Section: 2.2.2.4 (lines 1171-1173)
- Quote: "If the server request results in data being returned, the data will precede any other data streams returned from the server except warnings. Row data MUST be preceded by a description of the column names and data types."
- Applies to 7.1 client: parse (a ROW before any COLMETADATA is a protocol error)
- Test idea: the fake server sends a ROW (0xD1) with no preceding COLMETADATA. The client must fail cleanly, not crash or read out of bounds.
- Disposition: test

### SRV-005
- Section: 2.2.2.5 (lines 1178-1179)
- Quote: "When a stored procedure is executed by the server, the server MUST return a status value. This is a 4-byte integer and is sent via the RETURNSTATUS token."
- Applies to 7.1 client: parse
- Test idea: the fake server sends `79 FE FF FF FF`. The client exposes return status -2 (a signed 32-bit LE value).
- Disposition: test

### SRV-006
- Section: 2.2.2.6 (lines 1192-1203)
- Quote: "The response format for execution of a stored procedure is identical regardless of whether the request was sent as SQL Batch ... or RPC Batch. ... For each output parameter, there is a corresponding return value, sent via the RETURNVALUE token."
- Applies to 7.1 client: parse
- Test idea: an RPC with two output parameters. The fake server sends two RETURNVALUE (0xAC) tokens, then RETURNSTATUS, then DONEPROC. The client maps both values.
- Disposition: test

### SRV-007
- Section: 2.2.2.7 (lines 1210-1213)
- Quote: "When executing a batch of SQL statements, the server MUST return a DONE token data stream for each set of results. All but the last DONE will have the DONE_MORE bit set in the Status field of the DONE token data stream."
- Applies to 7.1 client: parse
- Test idea: two result sets. The first DONE has status 0x0011 (MORE|COUNT), the last 0x0010. The client must keep reading after the first DONE and stop after the last.
- Disposition: test

### SRV-008
- Section: 2.2.2.7 (lines 1215-1218)
- Quote: "For stored procedures, completion of SQL statements in the stored procedure is indicated by a DONEINPROC token data stream for each SQL statement and a DONEPROC token data stream for each completed stored procedure."
- Applies to 7.1 client: parse
- Test idea: send DONEINPROC (0xFF) x2, then DONEPROC (0xFE). The client must not end the response at DONEINPROC.
- Disposition: test

### SRV-009
- Section: 2.2.2.9 (lines 1229-1231)
- Quote: "After a client has sent an interrupt signal to the server, the client MUST read returning data until the interrupt has been acknowledged. Attention messages are acknowledged in the DONE token data stream."
- Applies to 7.1 client: parse
- Test idea: same as MSG-005. A DONE without the DONE_ATTN bit received before the ack must not end the cancel wait.
- Coverage note: DEV-ATTENTION: tdslite sends no Attention; on a receive timeout it closes the connection
- Disposition: test

### SRV-010
- Section: 2.2.2.8 (lines 1218-1222), with 2.2.2.4 (line 1171) and 2.2.2.6 (line 1196)
- Quote: "Besides returning descriptions of Row data and the data itself, TDS provides a token data stream type for the server to send error and informational messages to the client. These are the ERROR token data stream and the INFO token data stream." / 2.2.2.4: "the data will precede any other data streams returned from the server except warnings." / 2.2.2.6: "the message starts with a single token stream of rows, informational messages, and error messages."
- Applies to 7.1 client: parse
- Test idea: INFO (a warning) before COLMETADATA and INFO between ROWs: all rows and all messages are delivered. An ERROR in an RPC response reaches the upper layer and makes the request fail.
- Added by the sequencing sweep (not in the original catalog).
- Disposition: test

---

## Attention (2.2.1.7, 2.2.4.3, 4.10, 4.19.2)

### ATN-001
- Section: 4.10 (line 10547-10575)
- Quote: Example bytes "06 01 00 08 00 00 01 00"
- Applies to 7.1 client: emit
- Test idea: A cancel sends exactly 8 bytes: type 0x06, status 0x01 (EOM), length 0x0008, no payload.
- Coverage note: DEV-ATTENTION: tdslite sends no Attention; on a receive timeout it closes the connection
- Disposition: test

### ATN-002
- Section: 2.2.1.7 (line 1084-1087)
- Quote: "The client can interrupt and cancel the current request by sending an Attention message. ... any TDS packet that is currently being sent MUST be finished before sending the Attention message. After the client sends an Attention message, the client MUST read until it receives an Attention acknowledgment."
- Applies to 7.1 client: both
- Test idea: Cancel during a large result. The fake server keeps streaming ROWs, then DONE with DONE_ATTN (0x0020). The client discards the rows and returns to idle only after DONE_ATTN, and a following query works.
- Coverage note: DEV-ATTENTION: tdslite sends no Attention; on a receive timeout it closes the connection
- Disposition: test

### ATN-003
- Section: 2.2.1.7 (line 1089-1093)
- Quote: "If a complete request has been sent to the server, sending a cancel requires sending an Attention packet. ... The Attention packet is the only way to interrupt a complete request that has already been sent to the server."
- Applies to 7.1 client: emit
- Test idea: After the EOM packet is sent, a cancel produces an 0x06 packet.
- Coverage note: DEV-ATTENTION: tdslite sends no Attention; on a receive timeout it closes the connection
- Disposition: test

### ATN-004
- Section: 2.2.1.7 (line 1095-1101)
- Quote: "If a complete request has not been sent to the server, the client MUST send the next packet with both ignore bit (0x02) and EOM bit (0x01) set in the status to cancel the request. ... When the ignore and EOM bits are set, the server does not send an attention acknowledgment, but instead returns a table response with a single DONE token (section 2.2.7.6) that has a status of DONE_ERROR to indicate that the incoming request was ignored."
- Applies to 7.1 client: both (only if the client can abort mid-send)
- Test idea: If supported: abort a multi-packet batch mid-way. The next packet has status 0x03, and the client then expects a DONE with DONE_ERROR (0x0002), not DONE_ATTN.
- Disposition: n/a: optional feature tdslite does not implement: cancelling a request while it is being sent (tdslite always sends a request whole; a failed send closes the connection)

### ATN-005
- Section: 2.2.4.3 (line 1576-1580)
- Quote: "If that function [out-of-band write] is not supported, the client MUST simply read and discard all of the data, except SESSIONSTATE data (section 2.2.7.21), from the server until the final DONE token, which acknowledges that the attention signal is read."
- Applies to 7.1 client: parse (SESSIONSTATE is 7.4, so for 7.1 discard everything)
- Test idea: Same as ATN-002.
- Coverage note: DEV-ATTENTION: tdslite sends no Attention; on a receive timeout it closes the connection
- Disposition: test

### ATN-006
- Section: 4.19.2 (line 12471-12495)
- Quote: "The client reads and discards any data received between the time the interrupt was sent and the interrupt acknowledgment was received. The interrupt acknowledgment from the server is a bit set in the status field of the DONE token." / "[There might be or might not be a DONE token with the DONE_MORE bit clear prior to the DONE token with the DONE_ATTN bit set.]"
- Applies to 7.1 client: parse
- Test idea: The fake server sends `DONE(status=0x0000)` (final-looking) and then, in a separate packet, `DONE(status=0x0020)`. The client must not treat the first DONE as the end of the cancel; it waits for DONE_ATTN.
- Coverage note: DEV-ATTENTION: tdslite sends no Attention; on a receive timeout it closes the connection
- Disposition: test

### ATN-007
- Section: 4.19.1 (line 12444-12469)
- Quote: Server stream for a 3-statement batch: "COLMETADATA, ROW..., DONE (with DONE_COUNT & DONE_MORE bits set), DONE (for UPDATE, with DONE_COUNT & DONE_MORE bits set), COLMETADATA, ROW..., DONE (with DONE_COUNT bit set)"
- Applies to 7.1 client: parse
- Test idea: Replay this token sequence from the fake server. The client yields 2 result sets plus an update count, and finishes on the DONE without DONE_MORE.
- Disposition: test

### ATN-008
- Section: <8> (line 13792-13794)
- Quote: "Not all pre-SQL Server 7.0 servers support the attention signal by using the message header. The older implementation was for the client to send a 1-byte message (no header) containing "A" by using the out-of-band write."
- Applies to 7.1 client: not-7.1 (pre-7.0 servers only)
- Test idea: N/A.
- Disposition: n/a: informative (pre-SQL Server 7.0 attention through a 1-byte out-of-band write; not TDS 7.x)

---

## 7. Client state machine (3.1, 3.2) and server reactions (3.3)

### SEQ-001
- Section: 2.2.2.2 Login Response (line 1136)
- Quote: "The Login Response message is a token stream that consists of information about the server's characteristics, optional information and error messages, and finally, a completion message."
- Applies to 7.1 client: parse
- Test idea: Replay the golden login response (section F). The client reports a successful login with database=master, language=us_english, packet size 4096.
- Disposition: test

### SEQ-002
- Section: 2.2.2.2 (line 1145)
- Quote: "The server can send, as part of the login response, one or more ENVCHANGE token data streams if the login changed the environment and the associated notification flag was set."
- Applies to 7.1 client: parse
- Test idea: A login response with 0, 1 or 4 ENVCHANGE tokens before LOGINACK. All of them must be accepted.
- Disposition: test

### SEQ-003
- Section: 2.2.2.2 (line 1150)
- Quote: "A done packet MUST be present as the final part of the login response, and a DONE token data stream is the last thing sent in response to a server login request."
- Applies to 7.1 client: parse (server MUST; the client should treat a missing final DONE as structurally invalid)
- Test idea: The server sends LOGINACK with EOM set but no DONE. The client must not report success, or must report a protocol error (as SEQ-020 requires). With DONE appended, it succeeds.
- Coverage note: DEV-LOGIN-NO-DONE: a response ending after LOGINACK without a final DONE is accepted
- Disposition: test

### SEQ-004
- Section: 2.2.7.14 LOGINACK (line 6695)
- Quote: "If a LOGINACK is not received by the client as part of the login procedure, the login to the server is unsuccessful."
- Applies to 7.1 client: parse
- Test idea: The server replies ERROR(18456, class 14) + DONE (DONE_ERROR) with no LOGINACK. The client reports a login failure, exposes the error number and text, and closes.
- Disposition: test

### SEQ-005
- Section: 3.2.5.4 (line 7894)
- Quote: "If the response received from the server contains a structurally valid Login response indicating a successful login and no Routing response is detected, the TDS client MUST indicate successful Login completion to the upper layer and enter the "Logged In" state."
- Applies to 7.1 client: client behaviour (3.2.5.4 state transition)
- Test idea: Golden login response → connect() returns success and the next query can be sent.
- Disposition: test

### SEQ-006
- Section: 3.2.5.4 (line 7903)
- Quote: "If the response received from the server does not contain a structurally valid Login response or it contains a structurally valid Login response indicating login failure, the TDS client MUST close the underlying transport connection, indicate an error to the upper layer, and enter the "Final State" state."
- Applies to 7.1 client: client behaviour (3.2.5.4 state transition)
- Test idea: Login failure response → the client closes the socket (the fake server sees EOF) and returns an error.
- Coverage note: DEV-LOGIN-FAIL-CLOSE
- Disposition: test

### SEQ-007
- Section: Appendix A <44> on 2.2.7.6 (line 13971)
- Quote: "When login fails for any reason, SQL Server might also send an error message followed by a DONE token. In this case, the server has already completed TDS version negotiation and has to send DoneRowCount as LONG or ULONGLONG based on the negotiated TDS version." ... "If the client TDS level is 7.0 or 7.1, DoneRowCount is always LONG."
- Applies to 7.1 client: parse
- Test idea: Login failure: ERROR + DONE with a **4-byte** row count (9-byte DONE). The client must parse exactly 9 bytes for the DONE and not over-read.
- Disposition: test

### SEQ-008
- Section: 3.2.5 (line 7715)
- Quote: "Whenever a TDS client receives a structurally invalid TDS message, it MUST close the underlying transport connection, indicate an error to the upper layer, and enter the "Final State" state."
- Applies to 7.1 client: client behaviour (3.2.5)
- Test idea: Send an unknown token byte (e.g. 0x55), a truncated ERROR (Length is larger than the remaining bytes), or NBCROW 0xD2 at 7.1. The client must close the connection and report an error, without hanging or crashing.
- Coverage note: DEV-INVALID-CLOSE: the error is reported, the connection stays open
- Disposition: test

### SEQ-009
- Section: 2.2.2.4 Row Data (line 1164)
- Quote: "If the server request results in data being returned, the data will precede any other data streams returned from the server except warnings. Row data MUST be preceded by a description of the column names and data types."
- Applies to 7.1 client: parse
- Test idea: ROW (0xD1) with no preceding COLMETADATA → structurally invalid → close or error (it must not crash).
- Disposition: test

### SEQ-010
- Section: 2.2.2.5 Return Status (line 1170)
- Quote: "When a stored procedure is executed by the server, the server MUST return a status value. This is a 4-byte integer and is sent via the RETURNSTATUS token."
- Applies to 7.1 client: parse
- Test idea: RPC response `79 05 00 00 00` → the client exposes return status 5.
- Disposition: test

### SEQ-011
- Section: 2.2.2.6 Return Parameters (line 1185)
- Quote: "For each output parameter, there is a corresponding return value, sent via the RETURNVALUE token."
- Applies to 7.1 client: parse
- Test idea: An RPC with 2 OUTPUT params → the server sends 2 RETURNVALUE tokens. The client exposes both by ordinal and by name.
- Coverage note: DEV-RETURNVALUE
- Disposition: test

### SEQ-012
- Section: 2.2.2.7 Response Completion (line 1193)
- Quote: "When executing a batch of SQL statements, the server MUST return a DONE token data stream for each set of results. All but the last DONE will have the DONE_MORE bit set in the Status field of the DONE token data stream. Therefore, the client can always tell after reading a DONE whether or not there are more results."
- Applies to 7.1 client: parse
- Test idea: Send DONE(0x0011, count 3) followed by DONE(0x0010, count 1). The client reports two results (3 and 1 rows affected) and finishes only after the second.
- Disposition: test

### SEQ-013
- Section: 2.2.2.7 (line 1201)
- Quote: "For stored procedures, completion of SQL statements in the stored procedure is indicated by a DONEINPROC token data stream for each SQL statement and a DONEPROC token data stream for each completed stored procedure."
- Applies to 7.1 client: parse
- Test idea: DONEINPROC(MORE|COUNT,1) RETURNSTATUS DONEPROC(0) → one row-count callback, then the response completes on DONEPROC.
- Disposition: test

### SEQ-014
- Section: 2.2.2.9 Attention Acknowledgment (line 1213)
- Quote: "After a client has sent an interrupt signal to the server, the client MUST read returning data until the interrupt has been acknowledged. Attention messages are acknowledged in the DONE token data stream."
- Applies to 7.1 client: parse/emit (if cancel is supported)
- Test idea: After receiving packet type 0x06, the server sends ROW ROW DONE(0x0020). The client discards the rows and returns "cancelled".
- Coverage note: DEV-ATTENTION: tdslite sends no Attention; on a receive timeout it closes the connection
- Disposition: test

### SEQ-015
- Section: 2.2.1.7 Attention (line 1084)
- Quote: "any TDS packet that is currently being sent MUST be finished before sending the Attention message. After the client sends an Attention message, the client MUST read until it receives an Attention acknowledgment."
- Applies to 7.1 client: emit
- Test idea: The fake server checks that no partial packet precedes the 8-byte `06 01 00 08 00 00 01 00` attention packet (section 4.10). Then it delays the ack. The client must keep reading and must not send a new request.
- Coverage note: DEV-ATTENTION: tdslite sends no Attention; on a receive timeout it closes the connection
- Disposition: test

### SEQ-016
- Section: 2.2.1.7 (line 1095)
- Quote: "If a complete request has not been sent to the server, the client MUST send the next packet with both ignore bit (0x02) and EOM bit (0x01) set in the status to cancel the request. ... When the ignore and EOM bits are set, the server does not send an attention acknowledgment, but instead returns a table response with a single DONE token (section 2.2.7.6) that has a status of DONE_ERROR to indicate that the incoming request was ignored."
- Applies to 7.1 client: emit + parse
- Test idea: The client aborts mid-request by sending status 0x03. The server replies with only `FD 02 00 00 00 00 00 00 00`. The client treats the request as cancelled/ignored, not as a server error with a message.
- Disposition: n/a: optional feature tdslite does not implement: cancelling a request while it is being sent (tdslite always sends a request whole; a failed send closes the connection)

### SEQ-017
- Section: 2.2.4.3 (line 1576)
- Quote: "If that function is not supported, the client MUST simply read and discard all of the data, except SESSIONSTATE data (section 2.2.7.21), from the server until the final DONE token, which acknowledges that the attention signal is read."
- Applies to 7.1 client: parse (SESSIONSTATE exception is not-7.1)
- Test idea: After the attention, the server sends COLMETADATA ROW ERROR DONE(ATTN). The client discards everything and does not surface the rows or the error as query results.
- Coverage note: DEV-ATTENTION: tdslite sends no Attention; on a receive timeout it closes the connection
- Disposition: test

### SEQ-018
- Section: 3.2.5.9 Sent Attention State (line 7974)
- Quote: "If the response is structurally valid and it does not acknowledge the Attention as described in section 2.2.1.7, then the TDS client MUST discard any data contained in the response and remain in the "Sent Attention" state." / "If the response is structurally valid and it acknowledges the Attention ..., then the TDS client MUST discard any data contained in the response, indicate the completion of the query to the upper layer together with the cause of the Attention ... and enter the "Logged In" state."
- Applies to 7.1 client: client behaviour (3.2.5.9), only if the client sends Attention
- Test idea: The server first completes the original response with DONE(final, no ATTN) in its own message, then sends a separate message with DONE(0x0020). The client must keep waiting after the first message and only return after the ATTN DONE.
- Coverage note: DEV-ATTENTION: tdslite sends no Attention; on a receive timeout it closes the connection
- Disposition: test

### SEQ-019
- Section: 4.19.2 (line 12488)
- Quote: "[The client reads and discards any data already buffered by the server until the acknowledgment is found. There might be or might not be a DONE token with the DONE_MORE bit clear prior to the DONE token with the DONE_ATTN bit set.]"
- Applies to 7.1 client: parse
- Test idea: A stream of `... FD 10 00 C1 00 05 00 00 00` (final DONE, no ATTN) followed by `FD 20 00 00 00 00 00 00 00`. The client must not stop at the first DONE while in the Sent-Attention state.
- Coverage note: DEV-ATTENTION: tdslite sends no Attention; on a receive timeout it closes the connection
- Disposition: test

### SEQ-020
- Section: 3.2.5.8 (line 7956)
- Quote: "If the response received from the server contains a structurally valid response, the TDS client MUST indicate the result of the request to the upper layer and enter the "Logged In" state." ... "If the response received from the server does not contain a structurally valid response, the TDS client MUST close the underlying transport connection, indicate an error to the upper layer, and enter the "Final State" state."
- Applies to 7.1 client: client behaviour (3.2.5.8)
- Test idea: After a valid batch response, a second query on the same connection succeeds. After a malformed response, the connection is closed and the next query fails cleanly.
- Coverage note: DEV-INVALID-CLOSE for the invalid-response half
- Disposition: test

### SEQ-021
- Section: 3.2.5.10 Routing Completed (line 7989), with 2.2.7.9 (lines 5887, 6081)
- Quote: "If the server decides to send the Routing ENVCHANGE token, the Routing ENVCHANGE token MUST be sent after the LOGINACK token in the login response." / "If a client is running TDS 7.1 to 7.3, type 20 can be sent only if the fReadOnlyIntent bit is set in the preceding LOGIN7 record."
- Applies to 7.1 client: parse (tolerate): tdslite never sets fReadOnlyIntent, so a type-20 ENVCHANGE is a server violation that the client must still walk past by its length
- Test idea: The server sends ENVCHANGE type 20 after LOGINACK while fReadOnlyIntent=0. The client either ignores it (skip by Length) or errors, and must not mis-parse what follows.
- Disposition: test

### SEQ-022
- Section: 3.3.5.9 (line 8414), server-side
- Quote: "If an attention packet (described in section 2) is received after the execution of the current client request, it SHOULD NOT deliver a cancel indication to the upper layer because there is no existing execution to cancel. The TDS server MUST send an attention acknowledgment to the TDS client and enter the "Logged In" state."
- Applies to 7.1 client: server-only (fixture behaviour). The client must accept an ack even when the request had already completed.
- Test idea: The response completes fully, then the client sends an attention (a race). The server sends a separate DONE(0x0020). The client must consume it and not leave it in the buffer for the next query.
- Disposition: n/a: server-only (and tdslite never sends an Attention)

### SEQ-023
- Section: 3.3.5.5 (line 8320), server-side
- Quote: "If the TDS server receives a LOGIN7 packet with standard login packet, but the login is invalid, the TDS server MUST send an ERROR packet, described in section 2, to the client. The TDS server MUST close the underlying transport connection"
- Applies to 7.1 client: parse: server-side MUST; the client consequence (a login error, not a connection error, followed by EOF) is testable
- Test idea: The server sends ERROR + DONE, then closes TCP. The client reports the login error, not a generic "connection reset".
- Disposition: test

### SEQ-024
- Section: 2.2.3.1.1 (line 1355)
- Quote: "If an unknown Type is specified, the message receiver SHOULD disconnect the connection. If a valid Type is specified, but is unexpected (per section 3), the message receiver SHOULD disconnect the connection. This applies to both the client and the server."
- Applies to 7.1 client: parse (packet layer; listed here because every token stream rides in type 0x04)
- Test idea: The server responds with packet type 0x01 instead of 0x04. The client disconnects with an error.
- Coverage note: DEV-UNEXPECTED-TYPE
- Disposition: test

### SEQ-025
- Section: 4.19.1 (line 12444)
- Quote: example stream: "COLMETADATA ... ROW ... DONE (with DONE_COUNT & DONE_MORE bits set) DONE (for UPDATE, with DONE_COUNT & DONE_MORE bits set) COLMETADATA ROW ... DONE (with DONE_COUNT bit set)". The column layout is garbled in extraction but legible.
- Applies to 7.1 client: parse
- Test idea: Three statements → result set 1 (n rows, DONE 0x11), UPDATE (DONE 0x11, no metadata), result set 2 with **new** COLMETADATA (DONE 0x10). The client must replace the metadata for the second set.
- Disposition: test

### SEQ-026
- Section: 2.2.4.3 (lines 1569-1572)
- Quote: "The DONE token (section 2.2.7.6) marks the end of the response for each executed SQL statement. Based on the SQL statement and the context in which it is executed, the server MAY generate a DONEPROC (section 2.2.7.8) or DONEINPROC (section 2.2.7.7) token instead."
- Applies to 7.1 client: parse
- Test idea: a procedure's statements end in DONEINPROC (DONE_MORE) and the procedure in DONEPROC. The client treats each like a DONE: it neither stops at a DONEINPROC with DONE_MORE nor misses the final DONEPROC.
- Added by the sequencing sweep (not in the original catalog).
- Disposition: test

---------------------------------------------------------------------------------------------------

## C. Per-token requirements (2.2.7.x)

### TOK-ALTM-001
- Section: 2.2.7.1 (line 4965)
- Quote: "The token value is 0x88." ... "ALTMETADATA and the corresponding ALTROW MUST be in the same result set."
- Applies to 7.1 client: parse (exists in 7.1; COMPUTE clause; supported by SQL Server 7.0–2008 R2 per <38>)
- Test idea: COLMETADATA ROW ALTMETADATA(Id=1) ALTROW(Id=1) DONE → the client either surfaces compute rows or skips them correctly. The next token must parse.
- Coverage note: DEV-ALTMETADATA
- Disposition: test

### TOK-ALTM-002
- Section: 2.2.7.1 (line 4976)
- Quote: "All ALTMETADATA data streams are grouped. A preceding COLMETADATA (section 2.2.7.4) MUST exist before an ALTMETADATA token. There might be COLINFO and TABNAME streams between COLMETADATA and ALTMETADATA."
- Applies to 7.1 client: parse
- Test idea: COLMETADATA TABNAME COLINFO ALTMETADATA ... → accepted. ALTMETADATA with no COLMETADATA → protocol error.
- Coverage note: DEV-ALTMETADATA for the valid half; out-of-place tokens are reported as errors
- Disposition: test

### TOK-ALTM-003
- Section: 2.2.7.1 (line 4990)
- Quote: "UserType = USHORT/ULONG; (changed to ULONG in TDS 7.2)" ... "TableName = US_VARCHAR ; (removed in TDS 7.2) / (NumParts 1*PartName) ; (introduced in TDS 7.2)" ... "ALTMETADATA = TokenType Count Id ByCols *(<ByCols> ColNum) 1*ComputeData"
- Applies to 7.1 client: parse. In 7.1: Count USHORT, Id USHORT, ByCols UCHAR, ColNum USHORT×ByCols, then per column: Op BYTE, Operand USHORT, UserType **USHORT**, Flags USHORT, TYPE_INFO, [TableName US_VARCHAR], ColName B_VARCHAR.
- Test idea: An ALTMETADATA with Count=1, ByCols=1, Op=0x4B (COUNT), Operand=1, UserType `00 00`, Flags `01 00`, INTN(4), ColName "" → the client walks exactly that many bytes.
- Coverage note: DEV-ALTMETADATA
- Disposition: test

### TOK-ALTM-004
- Section: 2.2.7.1 (line 5061)
- Quote: "Each ALTMETADATA token MUST have its own unique Id in the same result set. This Id lets the client correctly interpret later ALTROW data streams."
- Applies to 7.1 client: parse
- Test idea: Two ALTMETADATA tokens (Id 1 with INT, Id 2 with FLOAT), then ALTROW Id=2 → the client decodes it with the Id-2 layout.
- Coverage note: DEV-ALTMETADATA
- Disposition: test

### TOK-ALTM-005
- Section: 2.2.7.1 (line 5072)
- Quote: "AOPSTDEV = %x30 ... AOPSTDEVP = %x31 ... AOPVAR = %x32 ... AOPVARP = %x33 ... AOPCNT = %x4B ... AOPSUM = %x4D ... AOPAVG = %x4F ... AOPMIN = %x51 ... AOPMAX = %x52"
- Applies to 7.1 client: parse (informational)
- Test idea: An Op value outside the set is not specified. The client should just carry the byte.
- Coverage note: DEV-ALTMETADATA
- Disposition: test

### TOK-ALTM-006
- Section: 2.2.7.1 (line 5089, 5106)
- Quote: "With the exception of fNullable, all of these bit flags SHOULD be set to zero." / "TableName ... This field SHOULD never be sent because SQL statements that generate totals exclude NTEXT/TEXT/IMAGE."
- Applies to 7.1 client: parse
- Test idea: ALTMETADATA for an int column has no TableName. The client must not try to read one for non-LOB types.
- Coverage note: DEV-ALTMETADATA
- Disposition: test

### TOK-ALTR-001
- Section: 2.2.7.2 (line 5132)
- Quote: "The token value is 0xD3." ... "The ALTROW token is similar to the ROW_TOKEN, but also contains an Id field. This Id matches an Id given in ALTMETADATA (one Id for each SQL statement)." ... "Note ALTROW was deprecated in TDS 7.4."
- Applies to 7.1 client: parse
- Test idea: `D3 01 00 <TYPE_VARBYTE×Count>` → the client uses the Count and types of ALTMETADATA Id 1.
- Coverage note: DEV-ALTMETADATA
- Disposition: test

### TOK-ALTR-002
- Section: 2.2.7.2 (line 5156)
- Quote: "The ComputeData element is repeated Count times, where Count is specified in ALTMETADATA_TOKEN."
- Applies to 7.1 client: parse
- Test idea: ALTMETADATA Count=2 → ALTROW carries 2 values. Malformed: ALTROW Id with no matching ALTMETADATA → protocol error.
- Note: the extracted grammar line 5152 labels the definition "ALTMETADATA = TokenType Id 1*ComputeData". This is a spec typo for ALTROW.
- Coverage note: DEV-ALTMETADATA for the valid half; an unknown Id is reported as an error
- Disposition: test

### TOK-RV-001
- Section: 2.2.7.19 (line 6975)
- Quote: "Used to send the return value of an RPC to the client." ... "The token value is 0xAC." / "Multiple return values can exist per RPC. There is a separate RETURNVALUE token sent for each parameter returned."
- Applies to 7.1 client: parse
- Test idea: See SEQ-011.
- Coverage note: DEV-RETURNVALUE
- Disposition: test

### TOK-RV-002
- Section: 2.2.7.19 (line 6987, 7088)
- Quote: "Large Object output parameters are reordered to appear at the end of the stream. First the group of small parameters is sent, followed by the group of large output parameters. There is no reordering within the groups."
- Applies to 7.1 client: parse
- Test idea: The server sends ordinals 1, 3 (int), then 2 (text). The client maps values back to parameters by ParamOrdinal, not by arrival order.
- Coverage note: DEV-RETURNVALUE; tdslite exposes no return values, so only the stream walk is observable
- Disposition: test

### TOK-RV-003
- Section: 2.2.7.19 (line 6991)
- Quote: "A UDF cannot have return parameters. As such, if a UDF is executed as an RPC there is exactly one RETURNVALUE token sent to the client."
- Applies to 7.1 client: parse
- Test idea: RPC to a scalar UDF → one RETURNVALUE with Status 0x02.
- Coverage note: DEV-RETURNVALUE
- Disposition: test

### TOK-RV-004
- Section: 2.2.7.19 (line 6996–7073)
- Quote: "ParamName = B_VARCHAR ParamOrdinal = USHORT Status = BYTE UserType = USHORT/ULONG; (Changed to ULONG in TDS 7.2)" ... "RETURNVALUE = TokenType ParamOrdinal ParamName Status UserType Flags TypeInfo CryptoMetadata Value"
- Applies to 7.1 client: parse. 7.1 order on the wire: **0xAC, ParamOrdinal USHORT, ParamName B_VARCHAR, Status BYTE, UserType USHORT (2 bytes), Flags USHORT, TYPE_INFO, Value TYPE_VARBYTE**. CryptoMetadata is 7.4/encryption-only and absent. There is no length prefix.
- Note: the definition puts ParamOrdinal before ParamName, while the rules list puts ParamName first. Follow the definition order. The definition also lists "CryptoMetadata" without brackets, but it is 7.4-only.
- Test idea: `AC | 01 00 | 02 40 00 6F 00 | 01 | 00 00 | 00 00 | 26 04 | 04 2A 00 00 00` → ordinal 1, name "@o", OUTPUT, INTN(4) value 42 (19 bytes total). A 4-byte UserType reader misparses it.
- Coverage note: DEV-RETURNVALUE
- Disposition: test

### TOK-RV-005
- Section: 2.2.7.19 (line 7095)
- Quote: "Status: 0x01: If ReturnValue corresponds to OUTPUT parameter of a stored procedure invocation. 0x02: If ReturnValue corresponds to return value of User Defined Function."
- Applies to 7.1 client: parse
- Test idea: Status 0x01 vs 0x02 → the client classifies output param vs UDF result.
- Garbled: the parameter table is shifted. "The parameter name length..." is printed beside Flags, the Status text beside UserType, and so on. It is reconstructed by order.
- Coverage note: DEV-RETURNVALUE; the Status classification has no API to observe, the test checks the stream walk
- Disposition: test

### TOK-RV-006
- Section: 2.2.7.19 (line 7103)
- Quote: "Flags: These bit flags are described in least significant bit order. All of these bit flags SHOULD be set to zero. For a description of each bit flag, see section 2.2.7.4."
- Applies to 7.1 client: parse (ignore)
- Test idea: RETURNVALUE with Flags `01 00` (nullable) → no behavioural change, and parsing stays aligned.
- Coverage note: DEV-RETURNVALUE
- Disposition: test

### TOK-RV-007
- Section: 2.2.7.19 (line 7145)
- Quote: "Value: The type-dependent data for the parameter (within TYPE_VARBYTE)."
- Applies to 7.1 client: parse
- Test idea: Value NULL for INTN (`26 04 00`) → NULL output. NVARCHAR(4000) NULL → `FF FF`.
- Coverage note: DEV-RETURNVALUE
- Disposition: test

### TOK-ALTM-007
- Section: 2.2.7.1 (lines 5094-5097)
- Quote: "UserType: The user type ID of the data type of the column. Depending on the TDS version that is used, valid values are 0x0000 or 0x00000000, with the exceptions of data type timestamp (0x0050 or 0x00000050) and alias types (greater than 0x00FF or 0x000000FF)." / ColNum: "USHORT specifying the column number as it appears in the COMPUTE clause. ColNum appears ByCols times." / ALTMETADATA and ALTROW are "supported only by SQL Server 7.0, SQL Server 2000, SQL Server 2005, SQL Server 2008, and SQL Server 2008 R2" (<38>, <39>).
- Applies to 7.1 client: parse. In 7.1 UserType is a USHORT; an alias type (> 0x00FF) is just a value.
- Test idea: COMPUTE ... BY with ByCols = 1 (one ColNum) and an aggregate whose UserType is 0x0105: the client walks the token and the stream stays in sync.
- Added by the sequencing sweep (not in the original catalog).
- Coverage note: DEV-ALTMETADATA
- Disposition: test

### TOK-RV-008
- Section: 2.2.7.19 (lines 7040-7073)
- Quote: "RETURNVALUE = TokenType ParamOrdinal ParamName Status UserType Flags TypeInfo CryptoMetadata Value" with "CryptoMetaData = UserType BaseTypeInfo EncryptionAlgo [AlgoName] EncryptionAlgoType NormVersion ; (CryptoMetaData introduced in TDS 7.4)" and fEncrypted "(introduced in TDS 7.4)".
- Applies to 7.1 client: parse. In 7.1 there is no CryptoMetadata: Value directly follows TYPE_INFO.
- Test idea: RETURNVALUE tokens built without CryptoMetadata, followed by another token: the client must not look for encryption metadata.
- Added by the sequencing sweep (not in the original catalog).
- Coverage note: DEV-RETURNVALUE
- Disposition: test

### TOK-RV-009
- Section: 2.2.7.19 (lines 7110-7113)
- Quote: "UserType: The user type ID of the data type of the column. Depending on the TDS version that is used, valid values are 0x0000 or 0x00000000, with the exceptions of data type timestamp (0x0050 or 0x00000050) and alias types (greater than 0x00FF or 0x000000FF)."
- Applies to 7.1 client: parse (USHORT in 7.1)
- Test idea: a RETURNVALUE with UserType 0x0101 (an alias type) parses like any other.
- Added by the sequencing sweep (not in the original catalog).
- Coverage note: DEV-RETURNVALUE
- Disposition: test
