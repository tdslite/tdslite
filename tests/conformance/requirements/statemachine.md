# Requirements: statemachine

Extracted from [MS-TDS] rev 33.0 (`extras/docs/ms-tds-r33.0.pdf`). Each entry ends with a
`Disposition` line, checked by `tools/coverage.py`:

- `test`: one or more tests cite this ID in `TDS_SPEC` (deviations included).
- `n/a: <reason>`: does not bind tdslite as a TDS 7.1 client (not in 7.1, server-only,
  feature tdslite does not implement). Say which.
- `untestable: <reason>`: binds the client but cannot be observed through the harness.

### STM-001
- Section: 3.1 (line 7442-7446)
- Quote: "Once a connection has been established between the client and server, a complete message is sent from client to server. Following this, a complete response is sent from server to client (with the possible exception of when the client aborts the request), and the server then waits for the next request."
- Applies to 7.1 client: both
- Test idea: The client never sends a second request before the previous response's final DONE (without DONE_MORE) has been read, except for Attention.
- Disposition: test

### STM-002
- Section: 3.1.7 (line 7536-7537)
- Quote: "A TDS session is tied to the underlying established network protocol session. As such, loss or termination of a network connection is equivalent to immediate termination of a TDS session."
- Applies to 7.1 client: both
- Test idea: Close the fake server socket mid-response. The client reports a connection error and the connection object is unusable (it does not silently reconnect with the old session state).
- Disposition: test

### STM-003
- Section: 3.2.1 (line 7570-7592)
- Quote: "A TDS client SHOULD maintain the following states: Sent Initial TLS Negotiation Packet State (applies to only TDS 8.0) Sent Initial PRELOGIN Packet State Sent TLS/SSL Negotiation Packet State (applies to only TDS 7.x) Sent LOGIN7 Record with Complete Authentication Token State Sent LOGIN7 Record with SPNEGO Packet State Sent LOGIN7 Record with Federated Authentication Information Request State Logged In State Sent Client Request State Sent Attention State Routing Completed State Final State"
- Applies to 7.1 client: both. The 7.1 subset without TLS, SSPI or FedAuth is: Initial → Sent Initial PRELOGIN → Sent LOGIN7 (Complete Auth Token) → Logged In ⇄ Sent Client Request ⇄ Sent Attention, plus Routing Completed and Final.
- Test idea: Informational.
- Disposition: n/a: informative: 3.2.1 says implementations need not follow the state model "as long as their external behavior is consistent"; the externally visible behaviour of each state is tested under STM-006 to STM-033.

### STM-004
- Section: 3.2.2 (line 7596-7614) + <64>, <65>
- Quote: "A TDS client SHOULD implement the following three timers: Connection Timer. ... The default value SHOULD be 15 seconds. The implementation SHOULD allow the upper layer to specify a nondefault value, including an infinite value ... Client Request Timer. ... The default value is implementation-dependent. ... Cancel Timer. ... The default value is implementation-dependent. ... If a TDS client implementation implements any of the timers, it MUST implement their behavior according to this specification." / <64> "the default value for ... MDAC/WDAC and SNAC Client Request Timers is zero, which is interpreted as no timeout. For a SqlClient Client Request, the default value is 30 seconds." / <65> "the default setting for MDAC/WDAC and SNAC Cancel Timer values is 120 seconds. For a SqlClient Cancel Timer, the default value is 5 seconds."
- Applies to 7.1 client: both (SHOULD)
- Test idea: The fake server accepts TCP but never answers PRELOGIN. With the default connect timeout, the client fails within about 15 s (or its documented default). Set the timeout to N s and expect failure at about N s.
- Disposition: untestable: the timers live in the platform backends (per-operation socket/receive timeouts), outside network_io_base, and the fake server has no clock. Observation: socket and esp-idf backends default to 10 s per connection attempt and 30 s I/O; Arduino 30 s receive. The SHOULD default of 15 s for the whole connection establishment is not followed (10 s per TCP connect attempt, then the 30 s I/O timeout during login).

### STM-005
- Section: 3.2.2 (line 7616-7622)
- Quote: "A TDS client SHOULD request the transport to detect and indicate a broken connection if the transport provides such mechanism. If the transport used is TCP, it SHOULD use the TCP Keep-Alives [RFC1122] in order to detect a nonresponding server in case infinite connection timeout or infinite client request timeout is used. The default values of the TCP Keep-Alive values set by a TDS client are 30 seconds of no activity until the first keep-alive packet is sent and 1 second between when successive keep-alive packets are sent if no acknowledgement is received. The implementation SHOULD allow the upper layer to specify other TCP keep-alive values."
- Applies to 7.1 client: emit (SHOULD; platform-dependent, for example lwIP on ESP32)
- Test idea: Hosted build: check SO_KEEPALIVE / TCP_KEEPIDLE = 30 / TCP_KEEPINTVL = 1 on the socket. Otherwise mark it as a documented deviation.
- Disposition: untestable: socket options of the platform backends are not visible through network_io_base. Observation: no backend enables TCP keep-alive (grep: no SO_KEEPALIVE in src/tdslite-net), although the socket backend allows an infinite I/O timeout (set_socket_timeouts(..., 0) -> SO_RCVTIMEO 0), the case this SHOULD is about.

### STM-006
- Section: 3.2.4 (line 7636-7650)
- Quote: "A TDS client MUST support the following events from the upper layer: Connection Open Request ... Client Request ... SQL Command, Bulk Load, Transaction Manager Request, or an RPC. In addition, it SHOULD support the following event from the upper layer: Cancel Request ... If a client implementation of the TDS protocol supports the Cancel Request event, it MUST handle it as described in this specification."
- Applies to 7.1 client: emit
- Test idea: API coverage check: connect, execute (SQL batch and RPC) and, if offered, cancel. The spec lists Bulk Load and Transaction Manager as MUST, but tdslite intentionally omits them; record that as a deviation.
- Disposition: test

### STM-007
- Section: 3.2.4 (line 7655-7669)
- Quote: "When a TDS client receives a Connection Open Request from the upper layer in the "Initial State" state ...: If the TDS client implements the Connection Timer, it MUST start the Connection Timer if the connection timeout value is not infinite. If there is upper-layer request MARS support, it MUST set the B_MARS byte in the PRELOGIN message to 0x01. It MUST send a PRELOGIN message to the server ... If the transport does not report an error, it MUST enter the "Sent Initial PRELOGIN Packet" state. When a TDS client receives a Connection Open Request from the upper layer in any state other than the "Initial State" state of a TDS connection, it MUST indicate an error to the upper layer."
- Applies to 7.1 client: emit
- Test idea: (a) The first bytes on a new connection are a PRELOGIN (0x12) packet, never LOGIN7 directly. (b) Calling connect() on an already-connected object returns an error and sends no bytes.
- Note: tdslite's connect() on a connected driver closes the current TDS connection and opens a new one, rather than indicating an error. That is read as two upper-layer events (termination, then a Connection Open Request on a new connection, which starts in "Initial State"); the test checks that no state of the old connection carries over. The "MUST send a PRELOGIN" part fails (DEV-PRELOGIN).
- Disposition: test

### STM-008
- Section: 3.2.4 (line 7671-7685)
- Quote: "When a TDS client receives a Client Request from the upper layer in the "Logged In" state, it MUST perform the following actions: If the TDS client implements the Query Timer, it MUST start the Client Request Timer if the client request timeout value is not infinite. ... Send either SQL Command, Bulk Load, Transaction Manager Request, or a RPC message to the server. The message and its content MUST match the requested message from the Client Request. ... If the transport does not report an error, then enter the "Sent Client Request" state."
- Applies to 7.1 client: emit
- Test idea: Calling execute() before login completes, or after the connection closed, must error without sending bytes. After login, execute("X") sends exactly the type-0x01 message for "X".
- Disposition: test

### STM-009
- Section: 3.2.4 (line 7687-7703)
- Quote: "When a TDS client supporting the Cancel Request receives a Cancel Request from the upper layer in the "Sent Client Request" state, it MUST perform the following actions: If the TDS client implements the Cancel Timer, it MUST start the Cancel Timer if the Attention request timeout value is not infinite. Send an Attention message to the server. ... Enter the "Sent Attention" state."
- Applies to 7.1 client: emit (if cancel is supported)
- Test idea: See ATN-002. Calling cancel() while idle (Logged In) should not send 0x06, because the spec defines cancel only in Sent Client Request.
- Disposition: n/a: optional feature tdslite does not implement: Cancel Request (the SHOULD to support it is STM-006; the MUST to send Attention on request timeout is STM-030, DEV-ATTENTION).

### STM-010
- Section: 3.2.5 (line 7712-7714)
- Quote: "Whenever the TDS client enters either the "Logged In" state or the "Final State" state, it MUST stop the Connection Timer (if implemented and running), the Client Request Timer (if implemented and running), and the Cancel Timer (if implemented and running)."
- Applies to 7.1 client: both
- Test idea: Connect with a 2 s connect timeout to a fake server that logs in at 1 s, then idle for 5 s. The connection must stay open (no spurious timeout firing after login).
- Disposition: untestable: tdslite has no protocol-level timers; the backends arm a timeout per send/receive call, so none runs in Logged In or Final State. The fake server has no clock.

### STM-011
- Section: 3.2.5 (line 7716-7717)
- Quote: "Whenever a TDS client receives a structurally invalid TDS message, it MUST close the underlying transport connection, indicate an error to the upper layer, and enter the "Final State" state."
- Applies to 7.1 client: parse
- Test idea: Fuzz the fake-server responses: bad packet type, header Length < 8, a token length running past the message end, an unknown token type. Each time the client closes the socket and returns an error; the next call on the connection errors.
- Note: all four invalid streams tested (unknown data type, ROW without COLMETADATA, token Length past the message end, DONE truncated at EOM) are reported as errors, but the connection is kept open (DEV-INVALID-CLOSE).
- Disposition: test

### STM-012
- Section: 3.2.5 (line 7719-7720)
- Quote: "When a TDS client receives a table response (TDS packet type %x04) from the server, it MUST behave as follows, according to the state of the TDS client."
- Applies to 7.1 client: parse
- Test idea: The fake server replies with packet type 0x12 (or another non-0x04 type) to LOGIN7 or a batch. The client treats it as invalid.
- Disposition: test

### STM-013
- Section: 3.2.5.1 (line 7726-7736)
- Quote: "Applies to only TDS 8.0 ..."
- Applies to 7.1 client: not-7.1 (8.0 TLS-first)
- Test idea: N/A.
- Disposition: n/a: not in TDS 7.1 (TDS 8.0 only)

### STM-014
- Section: 3.2.5.2 (line 7740-7749)
- Quote: "If the response contains a structurally valid PRELOGIN response indicating a success, the TDS client MUST take action according to the Encryption option and Authentication scheme: ... the encryption option MUST be handled as described in the "Encryption" subsection of section 2.2.6.5 ... If encryption was negotiated in TDS 7.x, the TDS client MUST initiate a TLS/SSL handshake, send to the server a TLS/SSL message ... encapsulated in TDS packet(s) of type PRELOGIN (0x12), and enter the "Sent TLS/SSL negotiation packet" state."
- Applies to 7.1 client: parse
- Test idea: See PRL-012/013. A TLS-less client faced with negotiated encryption must take the error path (STM-016), not send plaintext LOGIN7.
- Disposition: test
### STM-015
- Section: 3.2.5.2 (line 7751-7779)
- Quote: "If encryption was not negotiated and the upper layer did not request full encryption, the TDS client MUST send to the server a Login message that contains the authentication scheme that is specified by the user and MUST enter one of the following three states, depending on the message sent: "Sent LOGIN7 record with Complete Authentication Token" state, if a login message that contains either of the following was sent. Standard authentication. ..."
- Applies to 7.1 client: emit
- Test idea: The fake server replies PRELOGIN with ENCRYPTION = 0x02, and the next client message is LOGIN7 (0x10) in plaintext.
- Disposition: test

### STM-016
- Section: 3.2.5.2 (line 7781-7783)
- Quote: "If encryption was not negotiated and the upper layer requested full encryption, then the TDS client MUST close the underlying transport connection, indicate an error to the upper layer, and enter the "Final State" state."
- Applies to 7.1 client: parse (only if the API has an "encrypt required" option)
- Test idea: If an encrypt=true option exists: the fake server replies NOT_SUP, and the client closes with an error and sends no LOGIN7.
- Disposition: n/a: optional feature tdslite does not implement: TDS 7.x encryption (the 7.1 path has no "encrypt required" option)

### STM-017
- Section: 3.2.5.2 (line 7785-7788)
- Quote: "If the response received from the server does not contain a structurally valid PRELOGIN response or it contains a structurally valid PRELOGIN response indicating an error, the TDS client MUST close the underlying transport connection, indicate an error to the upper layer, and enter the "Final State" state."
- Applies to 7.1 client: parse
- Test idea: See PRL-025. Also: the fake server answers PRELOGIN with an ERROR token stream (type 0x04 with 0xAA ... DONE). The client closes and surfaces the error.
- Disposition: test
### STM-018
- Section: 3.2.5.2 (line 7790-7793)
- Quote: "If NONCEOPT is specified in both the client PRELOGIN message and the server PRELOGIN message, the TDS client MUST maintain a state variable ..."
- Applies to 7.1 client: not-7.1 (NONCEOPT is 7.4)
- Test idea: N/A.
- Disposition: n/a: not in TDS 7.1 (introduced in 7.4: NONCEOPT)

### STM-019
- Section: 3.2.5.3 (line 7795-7854)
- Quote: "Applies to only TDS 7.x ... If login-only encryption was negotiated ..., then the first TDS packet of the Login message MUST be encrypted using TLS/SSL and encapsulated in a TLS/SSL message. All other TDS packets sent or received MUST be in plaintext. If full encryption was negotiated ..., then all subsequent TDS packets sent or received from this point on MUST be encrypted ... If the TLS/SSL layer indicates an error, the TDS client MUST close the underlying transport connection, indicate an error to the upper layer, and enter the "Final State" state."
- Applies to 7.1 client: both only if TLS is implemented (not in tdslite)
- Test idea: N/A without TLS.
- Disposition: n/a: optional feature tdslite does not implement: TDS 7.x TLS/SSL encryption inside PRELOGIN

### STM-020
- Section: 3.2.5.4 (line 7858-7883)
- Quote: "If the response received from the server contains a structurally valid Login response that indicates a successful login, and if the client used federated authentication ... the client MUST read the Login response stream to find the FEATUREEXTACK token and find the FEDAUTH FeatureId. ..."
- Applies to 7.1 client: not-7.1 (FedAuth is 7.4)
- Test idea: N/A.
- Disposition: n/a: not in TDS 7.1 (introduced in 7.4: federated authentication)

### STM-021
- Section: 3.2.5.4 (line 7885-7887)
- Quote: "If the response received from the server contains a structurally valid Login response indicating a successful login and no Routing response is detected, the TDS client MUST indicate successful Login completion to the upper layer and enter the "Logged In" state."
- Applies to 7.1 client: parse
- Test idea: The fake server sends ENVCHANGE(db) + INFO + LOGINACK + ENVCHANGE(packet size) + DONE(final). connect() returns success, and a query can then be sent.
- Disposition: test

### STM-022
- Section: 3.2.5.4 (line 7895-7897)
- Quote: "If the response received from the server contains a structurally valid Login response indicating a successful login and also contains a routing response (a Routing ENVCHANGE token) after the LOGINACK token, the TDS client MUST enter the "Routing Completed" state."
- Applies to 7.1 client: parse (in practice the Routing ENVCHANGE, type 20, is sent to 7.1-7.3 clients only if fReadOnlyIntent was set, per line 6081-6083)
- Test idea: The fake server sends LOGINACK, ENVCHANGE type 20 (routing to host:port) and DONE. The client must not report a usable connection on the original socket; see STM-031.
- Correction: the catalog marked this "parse". For tdslite it is unreachable (see Disposition).
- Disposition: n/a: server-only precondition: a server sends the Routing ENVCHANGE (type 20) to a 7.1-7.3 client only if fReadOnlyIntent is set in LOGIN7 (2.2.7.9), and tdslite never sets it (c02 login7_msg.type_flags_have_no_post_71_bits), so "Routing Completed" is unreachable.

### STM-023
- Section: 3.2.5.4 (line 7899-7901)
- Quote: "If the response received from the server does not contain a structurally valid Login response or it contains a structurally valid Login response indicating login failure, the TDS client MUST close the underlying transport connection, indicate an error to the upper layer, and enter the "Final State" state."
- Applies to 7.1 client: parse
- Test idea: The fake server replies ERROR(18456 "Login failed for user") + DONE(status 0x0002 DONE_ERROR) with no LOGINACK. connect() fails with the server message and the client closes the socket (the server sees FIN). A login response that is truncated or has no final DONE yields an error rather than a hang.
- Disposition: test

### STM-024
- Section: 3.2.5.5 (line 7903-7921)
- Quote: "If the response received from the server contains a structurally valid SSPI response message, the TDS client MUST send to the server a SSPI message (TDS packet type %x11) containing the data obtained from the applicable SSPI layer. ..."
- Applies to 7.1 client: not-7.1 for tdslite (SSPI is not implemented, though SSPI itself exists in 7.1). With fIntSecurity = 0, this state is never entered.
- Test idea: Negative: the fake server sends an SSPI token (0xED) in response to a SQL-auth login. The client treats it as an unexpected or invalid response and fails.
- Correction: the catalog said "not-7.1"; SSPI exists in 7.1. It is an optional feature tdslite does not implement.
- Disposition: n/a: optional feature tdslite does not implement: integrated authentication (SSPI). tdslite sends fIntSecurity = 0, so this state is never entered.

### STM-025
- Section: 3.2.5.6 (line 7923-7938)
- Quote: "If the response received from the server contains a structurally valid Login Response message that contains a FEDAUTHINFO token, the TDS client MUST generate a Federated Authentication message ..."
- Applies to 7.1 client: not-7.1 (7.4)
- Test idea: N/A.
- Disposition: n/a: not in TDS 7.1 (introduced in 7.4: FEDAUTHINFO)

### STM-026
- Section: 3.2.5.7 (line 7942-7948)
- Quote: "The TDS client waits for notification from the upper layer. If the upper layer requests a query to be sent to the server, the TDS client MUST send the appropriate request to the server and enter the "Sent Client Request" state. ... If the upper layer requests a termination of the connection, the TDS client MUST disconnect from the server and enter the "Final State" state. If the TDS client detects a connection error from the transport layer, the TDS client MUST disconnect from the server and enter the "Final State" state."
- Applies to 7.1 client: both
- Test idea: close() makes the fake server see a TCP close. There is no TDS "logout" message in the protocol, so the client should send no further bytes. The fake server dropping the socket while the client idles is reported on the next call.
- Note: tdslite has no explicit disconnect call on the driver; the upper layer ends a connection by destroying the driver or reconnecting (the backends close the socket). The tests cover the transport-error branch.
- Disposition: test

### STM-027
- Section: 3.2.5.8 (line 7956-7970)
- Quote: "If the response received from the server contains a structurally valid response, the TDS client MUST indicate the result of the request to the upper layer and enter the "Logged In" state. The client has the ability to return data/control to the upper layers while remaining in the "Sent Client Request" state while the complete response has not been received or processed. If the TDS client supports Cancel Request and the upper layer requests a Cancel Request ..., the TDS client will send an Attention message to the server, start the Cancel Timer, and enter the "Sent Attention" state. If the response received from the server does not contain a structurally valid response, the TDS client MUST close the underlying transport connection, indicate an error to the upper layer, and enter the "Final State" state."
- Applies to 7.1 client: parse
- Test idea: (a) A response split across many small packets, with tokens straddling packet boundaries, is decoded correctly. (b) A response whose final DONE has DONE_MORE set and then the stream ends: the client waits (until timeout) and does not report completion early.
- Disposition: test

### STM-028
- Section: 3.2.5.9 (line 7972-7985)
- Quote: "If the response is structurally valid and it does not acknowledge the Attention as described in section 2.2.1.7, then the TDS client MUST discard any data contained in the response and remain in the "Sent Attention" state. If the response is structurally valid and it acknowledges the Attention ..., then the TDS client MUST discard any data contained in the response, indicate the completion of the query to the upper layer together with the cause of the Attention (either an upper-layer cancellation ... or query timeout ...), and enter the "Logged In" state. If the response received from the server is not structurally valid, then the TDS client MUST close the underlying transport connection, indicate an error to the upper layer, and enter the "Final State" state."
- Applies to 7.1 client: parse
- Test idea: After cancel, the fake server sends a full result set ending in DONE(0x0000), then another message ending in DONE(0x0020). Row callbacks are not delivered after the cancel, completion is reported with the reason "cancelled" (or "timeout"), and the connection is reusable.
- Disposition: test

### STM-029
- Section: 3.2.6 (line 8019-8021)
- Quote: "If a TDS client implements the Connection Timer and the timer times out, then the TDS client MUST close the underlying connection, indicate the error to the upper layer, and enter the "Final State" state."
- Applies to 7.1 client: both
- Test idea: The fake server stalls after PRELOGIN (or after LOGIN7). Expect socket close plus a timeout error.
- Disposition: test

### STM-030
- Section: 3.2.6 (line 8023-8027)
- Quote: "If a TDS client implements the Client Request Timer and the timer times out, then the TDS client MUST send an Attention message to the server and enter the "Sent Attention" state. If a TDS client implements the Cancel Timer and the timer times out, then the TDS client MUST close the underlying connection, indicate the error to the upper layer, and enter the "Final State" state."
- Applies to 7.1 client: both
- Test idea: With a 1 s query timeout, the fake server does not answer a batch. Within about 1 s the client sends `06 01 00 08 00 00 xx 00`. (a) The server replies DONE_ATTN, and the client reports a timeout and stays usable. (b) The server never replies, and after the cancel timeout the client closes the socket. Note: closing the connection directly on query timeout without sending Attention deviates from this MUST.
- Disposition: test

### STM-031
- Section: 3.2.5.10 (line 7987-8003)
- Quote: "The TDS client MUST: Read the rest of the login response from the server, processing the remaining tokens until the final DONE token is read, as it does with a normal login response. Discard all information read from the original login response except for the routing information supplied in the Routing ENVCHANGE token. ... Close the original connection and enter the "Final State" state. The original connection cannot be used for any other purpose after the Routing ENVCHANGE token is read and the response is drained."
- Applies to 7.1 client: parse (only if fReadOnlyIntent is sent, or if the server misbehaves)
- Test idea: See STM-022. The client drains to DONE, closes the socket, and either reconnects to the routed host or reports "routing not supported". It must not send queries on the original socket.
- Disposition: n/a: server-only precondition: a server sends the Routing ENVCHANGE (type 20) to a 7.1-7.3 client only if fReadOnlyIntent is set in LOGIN7 (2.2.7.9), and tdslite never sets it (c02 login7_msg.type_flags_have_no_post_71_bits), so "Routing Completed" is unreachable.

### STM-032
- Section: 3.2.5.11 (line 8005-8009)
- Quote: "The "Final State" state is achieved when the application layer has finished the communication and the lower-layer connection is disconnected."
- Applies to 7.1 client: both
- Test idea: After any error path, further API calls fail fast without network I/O.
- Disposition: test

### STM-033
- Section: 3.2.7 (line 8031-8035)
- Quote: "Whenever an indication of a connection error is received from the underlying transport, the TDS client MUST close the transport connection, indicate an error to the upper layer, stop any timers if running, and enter the "Final State" state."
- Applies to 7.1 client: parse
- Test idea: The fake server sends an RST mid-row. The client returns an error, frees its buffers and does not crash.
- Disposition: test

### STM-034 (server, for fake server)
- Section: 3.3.3 (line 8089-8094)
- Quote: "When a client makes a connection request, the transport layer listening endpoint will initialize all resources required for this connection. The server will be ready to receive a Pre-Login message (section 2.2.1.1)."
- Applies to 7.1 client: server-only
- Test idea: The fake server starts in Initial and expects PRELOGIN.
- Disposition: n/a: server-only

### STM-035 (server)
- Section: 3.3.5.1 (line 8120-8142)
- Quote: "The packet SHOULD be a PRELOGIN packet ... or a TLS ClientHello ... If the first packet is not a structurally correct PRELOGIN packet, or if the PRELOGIN packet does not contain the client version as the first option token, or if the first packet is not indicated to be a TLS ClientHello, the TDS server MUST close the underlying transport connection ... Return to the client a PRELOGIN structure wrapped in a table response (0x04) packet and enter the "TLS/SSL Negotiation" state if encryption is negotiated. Return to the client a PRELOGIN structure wrapped in a table response (0x04) packet and enter unencrypted "Login Ready" state if encryption is not negotiated."
- Applies to 7.1 client: server-only (stimulus: the PRELOGIN response is sent in a 0x04 packet)
- Test idea: The fake server validates that the client's first packet is 0x12 with VERSION first, and otherwise closes. That catches client bugs as a test failure.
- Disposition: n/a: server-only (its client-side counterpart, PRELOGIN first, is STM-007 / DEV-PRELOGIN)

### STM-036 (server)
- Section: 3.3.5.1 (line 8144-8156), 3.3.5.4 (line 8189-8211)
- Quote: FEDAUTHREQUIRED / NONCEOPT state variables; "PRELOGIN Ready State Applies to only TDS 8.0"
- Applies to 7.1 client: not-7.1 (7.4 / 8.0)
- Test idea: N/A.
- Disposition: n/a: not in TDS 7.1 (7.4 / 8.0)

### STM-037 (server)
- Section: 3.3.5.2 (line 8160-8169)
- Quote: "A TLS/SSL negotiation packet is a PRELOGIN (0x12) packet header encapsulated with TLS/SSL payload. The TDS server MUST exchange a TLS/SSL negotiation packet with the client and reenter this state until the TLS/SSL negotiation is successfully completed. In this case, the TDS server enters the "Login Ready" state"
- Applies to 7.1 client: server-only (TLS only)
- Test idea: N/A without TLS.
- Disposition: n/a: server-only (TLS negotiation)

### STM-038 (server)
- Section: 3.3.5.5 (line 8305-8315)
- Quote: "If the TDS server receives a valid LOGIN7 packet with standard login, the TDS server MUST respond to the TDS client with a LOGINACK (0xAD) described in section 2 indicating login succeed. The TDS server MUST enter the "Logged in" state or enter the "Routing Completed" state if the server decides to route."
- Applies to 7.1 client: server-only (happy-path stimulus)
- Test idea: The fake server's happy-path login reply contains LOGINACK 0xAD.
- Disposition: n/a: server-only (the happy-path stimulus every login test uses)

### STM-039 (server)
- Section: 3.3.5.5 (line 8320-8327)
- Quote: "If the TDS server receives a LOGIN7 packet with standard login packet, but the login is invalid, the TDS server MUST send an ERROR packet ... to the client. The TDS server MUST close the underlying transport connection ... If the packet received is not a structurally valid LOGIN7 packet, the TDS server will not send any response to the client. The TDS server MUST close the underlying transport connection"
- Applies to 7.1 client: server-only. Stimuli: (a) ERROR followed by close, (b) silent close.
- Test idea: (a) The fake server sends ERROR + DONE and then closes; the client reports the login error text, not just "connection reset". (b) The fake server closes with no bytes after LOGIN7; the client reports a connection error promptly, without hanging.
- Disposition: test

### STM-040 (server)
- Section: 3.3.5.5 (line 8317-8318), 3.3.5.6 (line 8329-8357)
- Quote: "If the TDS server receives a LOGIN7 packet with SSPI Negotiation packet, the TDS server MUST enter the "SPNEGO Negotiation" state."
- Applies to 7.1 client: server-only, not exercised (no SSPI)
- Test idea: N/A.
- Disposition: n/a: server-only (SSPI, not used by tdslite)

### STM-041 (server)
- Section: 3.3.5.5 FedAuth branches, 3.3.5.7 (line 8215-8303, 8359-8391)
- Quote: "If the TDS server receives a valid LOGIN7 message with the FEDAUTH FeatureId ..."
- Applies to 7.1 client: not-7.1 (7.4)
- Test idea: N/A.
- Disposition: n/a: not in TDS 7.1 (introduced in 7.4: federated authentication)

### STM-042 (server)
- Section: 3.3.5.8 (line 8395-8399)
- Quote: "If a TDS of type 1, 3, 7, or 14 (see section 2.2.3.1.1) arrives, then the TDS server begins processing by raising an event to the upper layer containing the data of the client request and entering the "Client Request Execution" state. If any other TDS types arrive, the server MUST enter the "Final State" state."
- Applies to 7.1 client: server-only. Implication for the client: once logged in, it may send only types 0x01, 0x03, 0x07 and 0x0E (and 0x06 Attention during a request).
- Test idea: The fake server asserts that every post-login client packet type is in {0x01, 0x03, 0x07, 0x0E, 0x06 during execution}, and otherwise fails the test.
- Disposition: test

### STM-043 (server)
- Section: 3.3.5.9 (line 8403-8429)
- Quote: "If the upper layer notifies TDS that the client request has finished successfully, the TDS server MUST send the results ... and enter the "Logged In" state. If the upper layer notifies TDS that an error has been encountered during client request, the TDS server MUST send an error message ... If an attention packet ... is received during the execution of the current client request, it MUST deliver a cancel indication to the upper layer. If an attention packet ... is received after the execution of the current client request, it SHOULD NOT deliver a cancel indication ... The TDS server MUST send an attention acknowledgment to the TDS client and enter the "Logged In" state. If another client request packet is received during the execution of the current client request, the TDS server SHOULD queue the new client request ... If any other message type arrives, the server MUST close the connection and enter the "Final State" state."
- Applies to 7.1 client: server-only. Implications for the client: (1) an Attention sent after the response already completed still gets an acknowledgment, so the client must consume a DONE_ATTN even in that race. (2) Errors arrive as ERROR + DONE(error) in a normal response.
- Test idea: Race test. The fake server sends the complete response, and immediately after the client sends Attention, sends DONE(DONE_ATTN). The client must consume the stray DONE_ATTN before the next request's response, so it does not misattribute it.
- Disposition: n/a: server-only (the client implication, a stray DONE_ATTN after a completed response, only arises for a client that sends Attention; see DEV-ATTENTION)

### STM-044 (server)
- Section: 3.3.5.10 (line 8433-8435)
- Quote: "The TDS server SHOULD wait for connection closure initiated by the client and enter the "Final State" state. If any request is received from the client in this state, the server SHOULD close the connection with no response"
- Applies to 7.1 client: server-only
- Test idea: The fake server, after sending a routing response, closes on any further client bytes. A test fails if the client sends anything on the original socket.
- Disposition: n/a: server-only (routing is unreachable for tdslite, see STM-022)

### STM-045 (server)
- Section: 3.3.4 (line 8098-8100), 3.3.7 (line 8454-8457)
- Quote: "the upper layer can kill a connection. When this happens, the server MUST terminate the connection and recycle all resources for this connection. No response will be sent to the client." / "When there is a failure in under-layers, the server SHOULD terminate the TDS session without sending any response to the client."
- Applies to 7.1 client: server-only (stimulus: abrupt close with no TDS bytes)
- Test idea: The fake server kills the connection mid-request (KILL simulation). The client gets a transport error and enters Final.
- Disposition: test

### STM-046 (server)
- Section: 3.3.2 (line 8085-8086)
- Quote: "The TDS protocol does not regulate any timer on a data stream. The TDS server MAY implement a timer on any message found in section 2."
- Applies to 7.1 client: server-only
- Test idea: Informational.
- Disposition: n/a: server-only

### STM-047
- Section: 3.2.4 (line 7652-7654, 7677-7680, 7694-7696), 3.2.5.7 (line 7944-7945)
- Quote: "If there is upper-layer request MARS support, it MUST set the B_MARS byte in the PRELOGIN message to 0x01." / "If MARS is enabled, the client MUST keep track whether there is an outstanding active request. If this is the case, then the client MUST initiate a new SMP session, or else an existing SMP session MAY be used. ... If MARS is enabled, the TDS message MUST be passed through to the SMP layer." / "If MARS is enabled, the Attention message MUST be passed through to the SMP layer." / "If MARS is enabled, the TDS client MUST send the appropriate request to the SMP layer."
- Applies to 7.1 client: not-7.1 (MARS needs TDS 7.2 or later)
- Test idea: N/A. A 7.1 client never enables MARS.
- Disposition: n/a: not in TDS 7.1 (MARS and SMP need TDS 7.2 or later)

### STM-048
- Section: 3.2.2 (line 7612-7613)
- Quote: "For all three timers, a client can implement a minimum timeout value that is as short as required. If a TDS client implementation implements any of the timers, it MUST implement their behavior according to this specification."
- Applies to 7.1 client: both
- Test idea: The behaviour on expiry is STM-029 (connection timer) and STM-030 (request timer). tdslite's receive timeout during a request closes the connection instead of sending Attention, which is DEV-ATTENTION.
- Disposition: test
