# TDS 7.1 conformance: requirements and traceability

Source: [MS-TDS] revision 33.0 (2022-12-20), `extras/docs/ms-tds-r33.0.pdf`.
Target: a TDS 7.1 Revision 1 client (LOGIN7 TDSVersion `01 00 00 71`, SQL Server 2000 SP1 wire format),
which is what tdslite logs in as.

Every normative statement of the spec that can apply to a 7.1 client is an entry in
`requirements/<area>.md`, with the spec quote, its section, and a disposition:

- `test`: tests cite the ID in `TDS_SPEC(...)`. This includes tests skipped as known deviations.
- `n/a: <reason>`: doesn't bind tdslite as a 7.1 client: not in 7.1, server-only, informative, or an
  optional feature tdslite doesn't implement.
- `untestable: <reason>`: binds the client but can't be observed through the driver API plus the
  scripted server.

`python tools/coverage.py` fails if any entry has no disposition, if a `test` entry has no test citing it,
or if a test cites an ID that isn't in the catalog. The sections between `generated` markers below are
written by `python tools/coverage.py --update-doc`; don't edit them by hand.

## How the catalog was built

1. The spec text was extracted (`pdftotext -layout`) and catalogued in three passes: framing and data
   types, client messages and the state machine, and tokens.
2. Each area was then re-verified against the spec text, and the sections were re-read for statements the
   first pass missed. These were added with new IDs.
3. Every test was audited a second time, by a reader who didn't write it. The audit looked for tests that
   pass whatever the client does, expectations that contradict the 7.1 spec, and `n/a` used to avoid
   writing a test.

## Summary

<!-- generated:summary -->
| Area | Requirements | test | n/a | untestable |
|---|---:|---:|---:|---:|
| datatypes | 61 | 53 | 8 | 0 |
| login | 85 | 65 | 20 | 0 |
| packets | 48 | 33 | 15 | 0 |
| requests | 44 | 30 | 7 | 7 |
| sequencing | 71 | 65 | 6 | 0 |
| statemachine | 48 | 23 | 22 | 3 |
| tokens | 97 | 81 | 16 | 0 |
| **all** | **454** | **350** | **94** | **10** |
<!-- /generated:summary -->

## Known deviations

Each one is registered in `support/deviations/<area>.inc`. Its tests are skipped by default with the
reason printed, and fail under `TDS71_STRICT=1`. Delete the entry when the deviation is fixed; its tests
then run unconditionally.

<!-- generated:deviations -->
| ID | Section | Level | What tdslite does | Tests |
|---|---|---|---|---|
| DEV-PRELOGIN | 3.2.4, 3.3.5.1 | MUST | No PRELOGIN is sent: the client opens with LOGIN7. SQL Server accepts this from 7.x clients, but the spec requires PRELOGIN first. | `packets.encryption_is_negotiated_in_prelogin`<br>`prelogin.encryption_option_announces_no_encryption`<br>`prelogin.instance_mismatch_terminates_the_connection`<br>`prelogin.login_follows_a_response_parsed_by_offset`<br>`prelogin.malformed_responses_close_the_connection`<br>`prelogin.mars_on_in_the_response_does_not_start_smp`<br>`prelogin.option_table_is_well_formed`<br>`prelogin.optional_options_are_well_formed_and_not_from_later_versions`<br>`prelogin.prelogin_is_the_first_message`<br>`prelogin.server_requiring_encryption_stops_the_login`<br>`prelogin.version_is_the_first_option`<br>`sequencing.prelogin_response_is_a_tokenless_stream`<br>`statemachine.connection_open_sends_prelogin_first`<br>`statemachine.invalid_prelogin_response_closes_and_reports` |
| DEV-PACKETID | 2.2.3.2, 2.2.3.1.5 | MUST | PacketID is always 0: it is not incremented across the packets of a multi-packet message. (Servers currently ignore PacketID.) | `packets.packet_id_increments_within_a_message`<br>`packets_big_buffer.packet_id_wraps_modulo_256` |
| DEV-ATTENTION | 3.2.4, 3.2.5.8, 3.2.6 | MUST (if a request timer exists) | No Attention (cancel) support. When the receive timeout expires, the connection is closed instead of sending an Attention message and waiting for DONE_ATTN. | `sequencing.request_timeout_sends_attention_and_discards_until_acknowledged`<br>`statemachine.request_timer_expiry_sends_attention_and_completes_on_its_ack` |
| DEV-UNEXPECTED-TYPE | 2.2.3.1.1 | SHOULD | A server packet of an unexpected type (anything but 0x04) does not disconnect: its data is ignored. | `packets.unexpected_server_packet_type_disconnects`<br>`packets.unknown_server_packet_type_disconnects`<br>`sequencing.unexpected_packet_type_disconnects` |
| DEV-LOGIN-FAIL-CLOSE | 3.2.5.4 | MUST | After a failed login, the connection is left open instead of being closed. | `login_response.failed_login_closes_the_connection`<br>`sequencing.failed_login_closes_the_connection`<br>`statemachine.failed_login_closes_the_connection` |
| DEV-INVALID-CLOSE | 3.2.5, 3.2.5.8 | MUST | A structurally invalid response (e.g. an unknown data type) is discarded and reported, but the connection stays open instead of being closed. | `sequencing.invalid_response_closes_the_connection`<br>`statemachine.structurally_invalid_response_closes_the_connection` |
| DEV-UPPER-EVENTS | 3.2.4 | MUST | Bulk Load and Transaction Manager Request client requests are not offered. | `sequencing.bulk_load_and_transaction_manager_requests` |
| DEV-RETURNVALUE | 2.2.7.19 | MUST | RETURNVALUE (0xAC) is treated as a USHORT-length token. In TDS 7.x it has no length field: its size follows from its TYPE_INFO, so the token stream loses sync. | `sequencing.returnvalue_tokens_have_no_length_field`<br>`sequencing.udf_called_as_rpc_returns_one_returnvalue`<br>`tokens.returnvalue_is_a_variable_length_class_token_without_a_length` |
| DEV-ALTMETADATA | 2.2.7.1, 2.2.7.2 | MUST | ALTMETADATA/ALTROW (COMPUTE results) are not parsed: the rest of the response is discarded and reported as a response error. | `sequencing.compute_by_with_several_compute_clauses`<br>`sequencing.compute_results`<br>`tokens.compute_result_tokens_of_a_71_server` |
| DEV-SSVARIANT | 2.2.5.5.4 | MUST | sql_variant (0x62) columns are not supported: the response is reported as an error. | `datatypes.sql_variant` |
| DEV-DECIMAL-WIDTH | 2.2.5.5.1.6 | MUST | sql_decimal requires the magnitude to have the precision's maximum width; the spec allows a narrower one (any of 4/8/12/16 bytes). Such values are reported invalid. | `datatypes.decimal_magnitude_narrower_than_the_precision_maximum` |
| DEV-LEGACY-TYPES | 2.2.5.4.3 | MUST | Legacy BYTELEN types CHAR/VARCHAR/BINARY/VARBINARY (0x2F/0x27/0x2D/0x25) and DECIMAL/NUMERIC (0x37/0x3F) are not parsed. | `datatypes.legacy_bytelen_character_and_binary_types`<br>`datatypes.legacy_decimal_and_numeric_types` |
| DEV-NULLTYPE-VALUE | 2.2.5.4.1 | MUST | tdslite defines NULLTYPE as 0x01 instead of 0x1F: a 0x1F column is rejected as an unknown type, and the undefined type code 0x01 is accepted as a zero-length column. (No wire impact with SQL Server, which never sends NULLTYPE.) | `datatypes.nulltype_column_carries_no_data`<br>`datatypes.type_code_0x01_is_not_a_data_type` |
| DEV-DECIMAL-PRECISION | 2.2.5.5.1.6 | MUST | sql_decimal decodes only precision 1-18: decimal/numeric values of precision 19-38 (8-, 12- and 16-byte magnitudes) are reported invalid. The raw field bytes are delivered correctly. | `datatypes.decimal_precision_above_18_is_interpreted` |
| DEV-TEXT-LENGTH | 2.2.5.4.3 | MUST | TEXT/NTEXT/IMAGE value lengths are not range-checked: a length above 0x7FFFFFFF (other than the 0xFFFFFFFF NULL) is taken at face value, so the client waits for the data and reports a lost connection instead of rejecting the response as malformed (\"No other length specification is supported\"). | `datatypes.text_value_length_above_2_gigabytes_is_invalid`<br>`tokens.text_length_above_2_gigabytes_is_rejected` |
| DEV-LOGIN-NO-DONE | 2.2.2.2, 3.2.5.4 | MUST | Login is reported successful as soon as a LOGINACK is seen, even if the login response ends (EOM) without a final DONE, or its last DONE has DONE_MORE set. Such a response is not structurally valid, so the login MUST fail. (A connection lost after the LOGINACK is handled correctly.) | `sequencing.login_without_final_done_is_not_successful` |
<!-- /generated:deviations -->

In strict mode, the multi-packet tests also fail on the PacketID wire check (DEV-PACKETID), even when what
they test is correct.

## Library observations that are not spec violations

- **MONEY parameters:** they're sent as the caller's bytes. A host `int64` passed for MONEY puts its two
  halves in the wrong order; the spec wants the more significant half first.
- **@stmt/@params maximum length:** `execute_rpc` writes it in host byte order. That's correct only on
  little-endian hosts.
- **Collations:** they're skipped and not exposed in `tds_column_info`, so an application can't tell which
  code page varchar data is in.
- **NULL parameters:** the API can't express a NULL char/binary parameter. An empty value is sent with
  length 0, never 0xFFFF. Decimal, text, ntext and image parameters are refused.
- **Return values:** RETURNSTATUS and RETURNVALUE values aren't exposed, so those tests can only check that
  the stream stays in sync.
- **Unknown tokens:** tdslite skips every token it doesn't know by a USHORT length, whatever its class.
  That's correct for every 7.1 token tdslite doesn't parse, but would lose sync on a later-version
  zero-length or fixed-length token.
- **Timers (backends, untestable here):**
  - The socket and esp-idf backends use 10 s per TCP connect attempt; the spec's SHOULD is 15 s for the
    whole connection setup.
  - No backend enables TCP keep-alive, although the socket backend allows an infinite I/O timeout.

## Spec ambiguities and how the harness resolves them

The PDF's text extraction garbles several tables, and the spec contradicts itself in places. Where a test
depends on one of these, it follows the reading below.

**Packets**
- **Packet Length ≥ 512 (2.2.3.1.3):** read as a bound on the packet size; final packets may be short.
- **"Non-final packets must be full":** a MUST only from TDS 7.3. For 7.1 it's an advisory, never a failure.
- **Status table (2.2.3.1.2):** the values sit one row off from their descriptions. Reconstructed as 0x01
  EOM, 0x02 IGNORE, 0x08 RESETCONNECTION, 0x10 RESETCONNECTIONSKIPTRAN (7.3).
- **SPID (2.2.3.1.4):** the client MAY echo the server's SPID. Tests accept 0 or the echoed value, except
  in LOGIN7, which must be 0.
- **Notes <1>, <17> and <63>:** the tables are column-garbled; they were reconstructed by row order.

**Login**
- **LOGIN7 fixed part:** 86 bytes for 7.1. ibChangePassword, cchChangePassword and cbSSPILong are
  "introduced in TDS 7.2".
- **LOGIN7 ABNF version comments:** they're shifted by a line on OptionFlags2 and TypeFlags. Resolved by
  the `(X / FRESERVEDBIT)` alternation: fOLEDB is 7.2, fReadOnlyIntent is 7.4, and fTranBoundary and
  fCacheConnect are pre-7.2 only.
- **fUseDB and similar flags:** the spec allows either value. Tests check that the client behaves
  consistently with what it sent.
- **LOGINACK TDSVersion higher than requested:** the spec gives no client reaction, so it isn't tested.

**Requests**
- **ALL_HEADERS:** the SQLBatch, RPC and Transaction Manager grammars show it unconditionally; only 2.2.5.3
  says "introduced in TDS 7.2". The harness requires it to be absent for 7.1. All section 4 examples are
  7.2 messages.
- **SSPI (2.2.6.8, 2.2.7.22):** the grammar says BYTESTREAM / US_VARBYTE, the table says US_VARCHAR /
  B_VARBYTE. Not used by tdslite; the token is skipped by its USHORT length.
- **All-zero collation on parameters:** this "raw collation" is valid (2.2.5.1.2), so it isn't a deviation.

**Tokens**
- **TABNAME (2.2.7.23):** the 7.1 Revision 1 grammar is interleaved. The test sends both plausible forms
  and only requires skip-by-Length.
- **COLMETADATA TableName** for text/ntext/image is a single US_VARCHAR in 7.1 (multi-part from 7.2). The
  spec states this for ALTMETADATA only; it's inferred for COLMETADATA.
- **COLMETADATA Flags:** the version that introduced bits 13–15 is garbled. The test sets every bit
  reserved in 7.1 and requires a result identical to Flags = 0x0001.
- **DONEINPROC "MUST be followed by DONEPROC or DONEINPROC":** example 4.9 has RETURNSTATUS in between. The
  harness follows the example.
- **Severity ≥ 20 (2.2.7.10):** the connection "can also terminate", meaning the server closes it. The
  client isn't required to; tests require the failure to be reported.
- **Out-of-range ENVCHANGE packet size:** the client must keep sending valid packets. Clamping and ignoring
  both conform.

**Sequencing**
- **Example 4.9 is TDS 7.2** (its DONE row counts are 8 bytes). It's replayed in the 7.1 form.
- **RETURNVALUE:** the rules list puts ParamName first, the definition ParamOrdinal; the definition is
  followed. CryptoMetadata is 7.4-only, so it's absent in 7.1.
- **ALTROW:** its definition is labelled "ALTMETADATA =", taken as a typo.
- **Attention:** due on a request timeout only, not when the connection fails.
- **Bulk load and Transaction Manager requests:** STM-006 makes offering them a MUST, so they're a
  deviation (DEV-UPPER-EVENTS), not an optional feature.
- **Connection Open on a connected driver:** tdslite closes the connection and opens a new one. Read as
  termination followed by a new Connection Open, not a deviation; the test checks that no state carries
  over.

**Data types**
- **Fixed-length values:** 2.2.5.4.2 says they have a BYTELEN prefix; 2.2.5.2.3 and real servers send none.
  The harness sends none in ROW data. Sending fixed types as their N-type is valid under either reading.
- **sql_variant:** tagged "introduced in TDS 7.2", but SQL Server 2000 (TDS 7.1) has it, so it's treated
  as 7.1. A NULL variant is LONGLEN 0.
- **Text NULL:** written as -1 in 2.2.5.4.3, but as a zero-length TextPointer in ROW (2.2.7.20). The -1
  form applies to parameters.
- **Char/binary upper bound:** 65534 (2.2.5.4.3) against 8000 for USHORTCHARBINLEN (2.2.5.1). 8000 applies
  in 7.1.
- **NVARCHAR "0 to 4000":** that range is in characters; the TYPE_VARLEN on the wire is in bytes.
- **Decimal magnitude:** called "signed", but the sign is in its own byte.

## Harness limitations

- **Timers:** the scripted server has no clock. A timer expiry is modelled as a receive with no data:
  `loopback_net` disconnects, while the `timeout_net` in c08 and c09 times out and keeps the connection.
- **Lost connections:** after the server cuts or closes the connection, a check that "the client closed
  the transport" can't tell the two apart. The other assertions in those tests (error reported, no
  reconnect) do.
- **Value semantics:** only what tdslite exposes can be checked: raw field bytes, `as<T>()`, `sql_money`,
  `sql_decimal`, the datetime types and message fields. Everything else is checked for parsing and stream
  sync only.

## Traceability matrix

<!-- generated:matrix -->
| ID | Section | Area | Disposition | Tests |
|---|---|---|---|---|
| COL-001 | 2.2.5.1.2 | datatypes | test | `c07_datatypes.cpp` `datatypes.character_types_with_collation`<br>`c07_datatypes.cpp` `datatypes.collation_is_consumed_as_five_bytes_whatever_its_content`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.collation_only_on_character_types` |
| COL-002 | 2.2.5.1.2 | datatypes | test | `c07_datatypes.cpp` `datatypes.collation_is_consumed_as_five_bytes_whatever_its_content` |
| COL-003 | 2.2.5.1.2 | datatypes | test | `c07_datatypes.cpp` `datatypes.collation_is_consumed_as_five_bytes_whatever_its_content` |
| COL-004 | 2.2.5.1.2 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.ushortlen_character_and_binary_types`<br>`c07_datatypes.cpp` `datatypes.collation_is_consumed_as_five_bytes_whatever_its_content`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.collation_only_on_character_types` |
| COL-005 | Appendix <10> | datatypes | test | `c07_datatypes.cpp` `datatypes.collation_is_consumed_as_five_bytes_whatever_its_content` |
| COL-006 | 2.2.5.1.2 | datatypes | test | `c07_datatypes.cpp` `datatypes.collation_is_consumed_as_five_bytes_whatever_its_content` |
| COL-007 | Appendix <10> | datatypes | n/a: informative (code-page lookup for a client that transcodes character data; tdslite delivers character data undecoded) |  |
| STR-001 | 2.2.5.2.1 | datatypes | test | `c04_sqlbatch.cpp` `sqlbatch.non_ascii_text_is_sent_as_utf16le_code_units`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.sql_batch_is_a_unicode_stream_sized_by_the_packet_header` |
| STR-002 | 2.2.5.2.2 | datatypes | test | `c07_datatypes.cpp` `datatypes.column_names_are_b_varchar_ucs2` |
| STR-003 | 2.2.5.2.2 | datatypes | test | `c07_datatypes.cpp` `datatypes.text_ntext_image_with_text_pointer`<br>`c07_datatypes.cpp` `datatypes.text_pointer_length_is_honoured` |
| STR-004 | 2.2.5.2.3 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.ushortlen_character_and_binary_types`<br>`c07_datatypes.cpp` `datatypes.fixed_length_types`<br>`c07_datatypes.cpp` `datatypes.text_ntext_image_with_text_pointer`<br>`c07_datatypes.cpp` `datatypes.sql_variant` (DEV-SSVARIANT) |
| STR-005 | 2.2.5.2.3 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.bytelen_types_value_encoding`<br>`c05b_rpc_param_types.cpp` `rpc_types.bytelen_types_null_is_length_zero`<br>`c07_datatypes.cpp` `datatypes.fixed_length_types` |
| STR-006 | 2.2.5.2.3 | datatypes | test | `c07_datatypes.cpp` `datatypes.charbin_null_and_empty_string_differ`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.null_parameters_of_bytelen_types_are_gen_null` |
| STR-007 | 2.2.5.2.3 | datatypes | test | `c07b_datatypes_emit.cpp` `datatypes_emit.character_and_binary_lengths_stay_in_the_regular_range` |
| DT-001 | 2.2.5.4.1 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.types_without_an_encoder_are_refused_not_misencoded`<br>`c07_datatypes.cpp` `datatypes.nulltype_column_carries_no_data` (DEV-NULLTYPE-VALUE)<br>`c07_datatypes.cpp` `datatypes.type_code_0x01_is_not_a_data_type` (DEV-NULLTYPE-VALUE) |
| DT-002 | 2.2.5.4.2 | datatypes | test | `c07_datatypes.cpp` `datatypes.fixed_length_types` |
| DT-003 | 2.2.5.4.2 | datatypes | test | `c07_datatypes.cpp` `datatypes.legacy_decimal_and_numeric_types` (DEV-LEGACY-TYPES) |
| DT-004 | 2.2.5.4.2 | datatypes | test | `c07_datatypes.cpp` `datatypes.fixed_length_types`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.integer_parameters_are_little_endian_intn_and_bitn` |
| DT-005 | 2.2.5.4.3 | datatypes | test | `c07_datatypes.cpp` `datatypes.decimal_and_numeric_of_every_storage_width`<br>`c07_datatypes.cpp` `datatypes.character_types_with_collation`<br>`c07_datatypes.cpp` `datatypes.legacy_bytelen_character_and_binary_types` (DEV-LEGACY-TYPES) |
| DT-006 | 2.2.5.4.3 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.no_type_newer_than_71_is_ever_sent` |
| DT-007 | 2.2.5.4.3 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.no_type_newer_than_71_is_ever_sent`<br>`c07_datatypes.cpp` `datatypes.sql_variant` (DEV-SSVARIANT) |
| DT-008 | 2.2.5.4.3 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.types_without_an_encoder_are_refused_not_misencoded`<br>`c07_datatypes.cpp` `datatypes.decimal_and_numeric_of_every_storage_width`<br>`c07_datatypes.cpp` `datatypes.values_with_a_length_the_type_does_not_allow_are_rejected` |
| DT-009 | 2.2.5.4.3 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.bytelen_types_value_encoding`<br>`c05b_rpc_param_types.cpp` `rpc_types.bytelen_lengths_the_spec_does_not_allow_are_refused`<br>`c07_datatypes.cpp` `datatypes.money_is_two_halves_more_significant_first`<br>`c07_datatypes.cpp` `datatypes.bitn_fltn_moneyn_datetimn`<br>`c07_datatypes.cpp` `datatypes.values_with_a_length_the_type_does_not_allow_are_rejected`<br>`c07_datatypes.cpp` `datatypes.nullable_type_value_length_selects_the_sql_type`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.money_and_datetime_parameters_use_moneyn_and_datetimn`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.parameters_with_invalid_lengths_are_never_sent` |
| DT-010 | 2.2.5.4.3 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.bytelen_types_value_encoding`<br>`c05b_rpc_param_types.cpp` `rpc_types.bytelen_lengths_the_spec_does_not_allow_are_refused`<br>`c07_datatypes.cpp` `datatypes.bitn_fltn_moneyn_datetimn`<br>`c07_datatypes.cpp` `datatypes.values_with_a_length_the_type_does_not_allow_are_rejected`<br>`c07_datatypes.cpp` `datatypes.nullable_type_value_length_selects_the_sql_type`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.money_and_datetime_parameters_use_moneyn_and_datetimn`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.parameters_with_invalid_lengths_are_never_sent` |
| DT-011 | 2.2.5.4.3 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.bytelen_types_value_encoding`<br>`c05b_rpc_param_types.cpp` `rpc_types.bytelen_lengths_the_spec_does_not_allow_are_refused`<br>`c07_datatypes.cpp` `datatypes.intn_of_every_width_and_null`<br>`c07_datatypes.cpp` `datatypes.values_with_a_length_the_type_does_not_allow_are_rejected`<br>`c07_datatypes.cpp` `datatypes.nullable_type_value_length_selects_the_sql_type`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.integer_parameters_are_little_endian_intn_and_bitn`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.parameters_with_invalid_lengths_are_never_sent` |
| DT-012 | 2.2.5.4.3 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.bytelen_types_value_encoding`<br>`c05b_rpc_param_types.cpp` `rpc_types.bytelen_lengths_the_spec_does_not_allow_are_refused`<br>`c07_datatypes.cpp` `datatypes.bitn_fltn_moneyn_datetimn`<br>`c07_datatypes.cpp` `datatypes.values_with_a_length_the_type_does_not_allow_are_rejected`<br>`c07_datatypes.cpp` `datatypes.nullable_type_value_length_selects_the_sql_type`<br>`c07_datatypes.cpp` `datatypes.float_values_are_ieee754`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.float_parameters_are_ieee754_fltn`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.parameters_with_invalid_lengths_are_never_sent` |
| DT-013 | 2.2.5.4.3 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.bytelen_types_value_encoding`<br>`c05b_rpc_param_types.cpp` `rpc_types.bytelen_types_null_is_length_zero`<br>`c05b_rpc_param_types.cpp` `rpc_types.bytelen_lengths_the_spec_does_not_allow_are_refused`<br>`c07_datatypes.cpp` `datatypes.guid_is_16_opaque_bytes`<br>`c07_datatypes.cpp` `datatypes.values_with_a_length_the_type_does_not_allow_are_rejected`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.guid_parameter_is_16_bytes_in_the_given_order`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.null_parameters_of_bytelen_types_are_gen_null`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.parameters_with_invalid_lengths_are_never_sent` |
| DT-014 | 2.2.5.4.3 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.bytelen_types_value_encoding`<br>`c05b_rpc_param_types.cpp` `rpc_types.bytelen_types_null_is_length_zero`<br>`c05b_rpc_param_types.cpp` `rpc_types.bytelen_lengths_the_spec_does_not_allow_are_refused`<br>`c07_datatypes.cpp` `datatypes.bitn_fltn_moneyn_datetimn`<br>`c07_datatypes.cpp` `datatypes.values_with_a_length_the_type_does_not_allow_are_rejected`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.integer_parameters_are_little_endian_intn_and_bitn`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.null_parameters_of_bytelen_types_are_gen_null`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.parameters_with_invalid_lengths_are_never_sent` |
| DT-015 | 2.2.5.4.3 | datatypes | n/a: not in TDS 7.1 (introduced in 7.3) |  |
| DT-016 | 2.2.5.4.3 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.bytelen_lengths_the_spec_does_not_allow_are_refused`<br>`c05b_rpc_param_types.cpp` `rpc_types.types_without_an_encoder_are_refused_not_misencoded`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.parameters_with_invalid_lengths_are_never_sent` |
| DT-017 | 2.2.5.4.3 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.bytelen_types_null_is_length_zero`<br>`c07_datatypes.cpp` `datatypes.intn_of_every_width_and_null`<br>`c07_datatypes.cpp` `datatypes.legacy_bytelen_character_and_binary_types` (DEV-LEGACY-TYPES)<br>`c07b_datatypes_emit.cpp` `datatypes_emit.null_parameters_of_bytelen_types_are_gen_null` |
| DT-018 | 2.2.5.4.3 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.ushortlen_character_and_binary_types`<br>`c07_datatypes.cpp` `datatypes.character_types_with_collation`<br>`c07_datatypes.cpp` `datatypes.binary_types_have_no_collation`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.character_and_binary_lengths_stay_in_the_regular_range` |
| DT-019 | 2.2.5.4.3 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.types_without_an_encoder_are_refused_not_misencoded`<br>`c07_datatypes.cpp` `datatypes.text_ntext_image_with_text_pointer` |
| DT-020 | 2.2.5.4.3 | datatypes | test | `c07_datatypes.cpp` `datatypes.sql_variant` (DEV-SSVARIANT) |
| DT-021 | 2.2.5.4.3 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.bytelen_types_value_encoding`<br>`c07_datatypes.cpp` `datatypes.intn_of_every_width_and_null`<br>`c07_datatypes.cpp` `datatypes.bitn_fltn_moneyn_datetimn`<br>`c07_datatypes.cpp` `datatypes.nullable_type_value_length_selects_the_sql_type` |
| DT-022 | 2.2.5.4.4 | datatypes | test | `c05_rpc.cpp` `rpc.statement_of_4000_characters_fits_and_4001_is_refused`<br>`c05_rpc.cpp` `rpc.values_longer_than_8000_bytes_are_refused`<br>`c05b_rpc_param_types.cpp` `rpc_types.ushortlen_character_and_binary_types`<br>`c05b_rpc_param_types.cpp` `rpc_types.zero_length_types_are_not_declared`<br>`c05b_rpc_param_types.cpp` `rpc_types.maximum_length_values`<br>`c05b_rpc_param_types.cpp` `rpc_types.odd_byte_unicode_values_are_refused`<br>`c07_datatypes.cpp` `datatypes.maximum_length_character_value`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.character_and_binary_lengths_stay_in_the_regular_range` |
| DT-023 | 2.2.5.4.3 | datatypes | test | `c07_datatypes.cpp` `datatypes.character_types_with_collation` |
| DT-024 | 2.2.5.4.3 | datatypes | test | `c07_datatypes.cpp` `datatypes.charbin_null_and_empty_string_differ` |
| DT-025 | 2.2.5.4.3 | datatypes | test | `c07_datatypes.cpp` `datatypes.text_value_length_above_2_gigabytes_is_invalid` (DEV-TEXT-LENGTH) |
| VAL-001 | 2.2.5.5.1.1 | datatypes | test | `c07_datatypes.cpp` `datatypes.integer_values_are_little_endian`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.integer_parameters_are_little_endian_intn_and_bitn` |
| VAL-002 | 2.2.5.5.1.2 | datatypes | test | `c07_datatypes.cpp` `datatypes.user_type_is_a_ushort_and_reserved_flags_are_ignored` |
| VAL-003 | 2.2.5.5.1.4 | datatypes | test | `c07_datatypes.cpp` `datatypes.money_is_two_halves_more_significant_first`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.money_and_datetime_parameters_use_moneyn_and_datetimn` |
| VAL-004 | 2.2.5.5.1.4 | datatypes | test | `c07_datatypes.cpp` `datatypes.money_is_two_halves_more_significant_first`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.money_and_datetime_parameters_use_moneyn_and_datetimn` |
| VAL-005 | 2.2.5.5.1.5 | datatypes | test | `c07_datatypes.cpp` `datatypes.float_values_are_ieee754`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.float_parameters_are_ieee754_fltn` |
| VAL-006 | 2.2.5.5.1.6 | datatypes | test | `c07_datatypes.cpp` `datatypes.decimal_value_is_sign_byte_and_scaled_magnitude`<br>`c07_datatypes.cpp` `datatypes.decimal_magnitude_narrower_than_the_precision_maximum` (DEV-DECIMAL-WIDTH)<br>`c07_datatypes.cpp` `datatypes.decimal_negative_zero_is_zero`<br>`c07_datatypes.cpp` `datatypes.precision_and_scale_come_from_type_info`<br>`c07_datatypes.cpp` `datatypes.decimal_precision_above_18_is_interpreted` (DEV-DECIMAL-PRECISION) |
| VAL-007 | 2.2.5.5.1.7 | datatypes | test | `c07_datatypes.cpp` `datatypes.guid_is_16_opaque_bytes`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.guid_parameter_is_16_bytes_in_the_given_order` |
| VAL-008 | 2.2.5.5.1.8 | datatypes | test | `c07_datatypes.cpp` `datatypes.smalldatetime_is_days_and_minutes`<br>`c07_datatypes.cpp` `datatypes.smalldatetime_field_order_and_range`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.money_and_datetime_parameters_use_moneyn_and_datetimn` |
| VAL-009 | 2.2.5.5.1.8 | datatypes | test | `c07_datatypes.cpp` `datatypes.datetime_is_days_and_three_hundredths`<br>`c07_datatypes.cpp` `datatypes.datetime_days_are_signed_and_ticks_are_three_hundredths`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.money_and_datetime_parameters_use_moneyn_and_datetimn` |
| VAL-010 | 2.2.5.5.1.8 | datatypes | n/a: not in TDS 7.1 (introduced in 7.3) |  |
| VAL-011 | 2.2.5.5.2 | datatypes | n/a: not in TDS 7.1 (introduced in 7.2) |  |
| VAL-012 | 2.2.5.5.3 | datatypes | n/a: not in TDS 7.1 (introduced in 7.2) |  |
| VAR-001 | 2.2.5.5.4 | datatypes | test | `c07_datatypes.cpp` `datatypes.sql_variant` (DEV-SSVARIANT) |
| VAR-002 | 2.2.5.5.4 | datatypes | test | `c07_datatypes.cpp` `datatypes.sql_variant` (DEV-SSVARIANT) |
| VAR-003 | 2.2.5.5.4 | datatypes | n/a: optional feature tdslite does not implement: sql_variant parameters (both rules constrain the sender of a variant) |  |
| TI-001 | 2.2.5.6 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.bytelen_types_value_encoding`<br>`c07_datatypes.cpp` `datatypes.fixed_length_types`<br>`c07_datatypes.cpp` `datatypes.intn_of_every_width_and_null`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.integer_parameters_are_little_endian_intn_and_bitn` |
| TI-002 | 2.2.5.6 | datatypes | n/a: not in TDS 7.1 (introduced in 7.3) |  |
| TI-003 | 2.2.5.6 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.types_without_an_encoder_are_refused_not_misencoded`<br>`c07_datatypes.cpp` `datatypes.decimal_and_numeric_of_every_storage_width`<br>`c07_datatypes.cpp` `datatypes.decimal_value_is_sign_byte_and_scaled_magnitude`<br>`c07_datatypes.cpp` `datatypes.legacy_decimal_and_numeric_types` (DEV-LEGACY-TYPES)<br>`c07_datatypes.cpp` `datatypes.precision_and_scale_come_from_type_info` |
| TI-004 | 2.2.5.6 | datatypes | test | `c05b_rpc_param_types.cpp` `rpc_types.bytelen_types_value_encoding`<br>`c05b_rpc_param_types.cpp` `rpc_types.ushortlen_character_and_binary_types`<br>`c07_datatypes.cpp` `datatypes.character_types_with_collation`<br>`c07_datatypes.cpp` `datatypes.binary_types_have_no_collation`<br>`c07_datatypes.cpp` `datatypes.text_ntext_image_with_text_pointer`<br>`c07_datatypes.cpp` `datatypes.legacy_bytelen_character_and_binary_types` (DEV-LEGACY-TYPES)<br>`c07_datatypes.cpp` `datatypes.collation_is_consumed_as_five_bytes_whatever_its_content`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.collation_only_on_character_types` |
| TI-005 | 2.2.5.6 | datatypes | test | `c07_datatypes.cpp` `datatypes.fixed_length_types`<br>`c07_datatypes.cpp` `datatypes.decimal_and_numeric_of_every_storage_width`<br>`c07b_datatypes_emit.cpp` `datatypes_emit.collation_only_on_character_types` |
| TI-006 | 2.2.5.6 | datatypes | n/a: not in TDS 7.1 (introduced in 7.2) |  |
| TI-007 | 2.2.7.4 COLMETADATA | datatypes | test | `c07_datatypes.cpp` `datatypes.text_ntext_image_with_text_pointer` |
| EK-001 | 2.2.5.7 | login | n/a: not in TDS 7.1 (column encryption is a TDS 7.4 feature extension) |  |
| FED-001 | 2.2.6.3 | login | n/a: not in TDS 7.1 (the FEDAUTH message needs the TDS 7.4 FeatureExt) |  |
| LGN-001 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.login7_is_sent_as_packet_type_0x10_ending_with_eom` |
| LGN-002 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.length_is_below_128k` |
| LGN-003 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.every_reference_lies_inside_the_message`<br>`c02_login7.cpp` `login7_msg.variable_data_does_not_overlap`<br>`c02_login7.cpp` `login7_msg.unused_parameters_have_zero_length`<br>`c02_login7.cpp` `login7_msg.empty_database_is_sent_with_length_zero` |
| LGN-004 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.fixed_portion_is_the_71_layout_of_86_bytes`<br>`c02_login7.cpp` `login7_msg.ib_host_name_is_never_zero` |
| LGN-005 | 2.2.6.4 | login | n/a: server-only (binds the reader: when a length is 0 the offset is ignored, so any offset the client writes conforms) |  |
| LGN-006 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.fixed_portion_is_the_71_layout_of_86_bytes` |
| LGN-007 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.length_field_is_the_whole_message` |
| LGN-008 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.tds_version_is_7_1_revision_1`<br>`c03_login_response.cpp` `login_response.rev1_loginack_version_is_accepted` |
| LGN-009 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.packet_size_is_the_requested_one`<br>`c02_login7.cpp` `login7_msg.requested_packet_size_is_within_the_valid_range` |
| LGN-010 | 2.2.6.4 | login | n/a: informative (any value conforms; tdslite sends 0x0BADC0DE by default) |  |
| LGN-011 | 2.2.6.4 | login | n/a: informative (any value conforms; tdslite sends 0 by default) |  |
| LGN-012 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.connection_id_is_zero` |
| LGN-013 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.option_flags1_describe_an_x86_ascii_ieee_client` |
| LGN-014 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.option_flags1_describe_an_x86_ascii_ieee_client` |
| LGN-015 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.option_flags1_describe_an_x86_ascii_ieee_client` |
| LGN-016 | 2.2.6.4 | login | n/a: informative (either value conforms; tdslite sends 0 = DUMPLOAD_ON, like example 4.2) |  |
| LGN-017 | 2.2.6.4 | login | n/a: informative (either value conforms; tdslite sends USE_DB_ON, and the database ENVCHANGE that asks for is accepted, see SEQ-002 and every login test) |  |
| LGN-018 | 2.2.6.4 | login | test | `c03_login_response.cpp` `login_response.initial_database_failure_with_init_db_fatal_fails_the_login`<br>`c03_login_response.cpp` `login_response.initial_database_warning_with_init_db_warn_still_logs_in` |
| LGN-019 | 2.2.6.4 | login | n/a: informative (either value conforms; tdslite sends SET_LANG_ON) |  |
| LGN-020 | 2.2.6.4 | login | n/a: informative (either value conforms; tdslite sends INIT_LANG_FATAL) |  |
| LGN-021 | 2.2.6.4 | login | n/a: informative (either value conforms; tdslite sends ODBC_ON; the session settings it implies are server behaviour) |  |
| LGN-022 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.option_flags2_has_no_integrated_security_and_no_71_only_bits` |
| LGN-023 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.option_flags2_has_no_integrated_security_and_no_71_only_bits` |
| LGN-024 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.option_flags2_has_no_integrated_security_and_no_71_only_bits` |
| LGN-025 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.type_flags_have_no_post_71_bits` |
| LGN-026 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.type_flags_have_no_post_71_bits` |
| LGN-027 | 2.2.6.4 | login | n/a: optional feature tdslite does not implement: read-only application intent (TypeFlags bit 5 is sent as 0 by default) |  |
| LGN-028 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.type_flags_have_no_post_71_bits` |
| LGN-029 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.byte_27_is_reserved_in_71` |
| LGN-030 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.byte_27_is_reserved_in_71` |
| LGN-031 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.byte_27_is_reserved_in_71` |
| LGN-032 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.byte_27_is_reserved_in_71` |
| LGN-033 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.byte_27_is_reserved_in_71` |
| LGN-034 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.byte_27_is_reserved_in_71` |
| LGN-035 | 2.2.6.4 | login | n/a: informative ("not used and can be set to zero"; tdslite sends 0) |  |
| LGN-036 | 2.2.6.4 | login | n/a: informative (the server ignores ClientLCID; tdslite sends 0) |  |
| LGN-037 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.strings_are_ucs2_with_character_counts_in_table_order`<br>`c02_login7.cpp` `login7_msg.non_ascii_password_is_obfuscated_utf16` |
| LGN-038 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.unused_parameters_have_zero_length` |
| LGN-039 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.unused_parameters_have_zero_length` |
| LGN-040 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.strings_are_ucs2_with_character_counts_in_table_order` |
| LGN-041 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.strings_are_ucs2_with_character_counts_in_table_order`<br>`c02_login7.cpp` `login7_msg.unused_parameters_have_zero_length`<br>`c02_login7.cpp` `login7_msg.empty_database_is_sent_with_length_zero` |
| LGN-042 | 2.2.6.4 | login | n/a: informative ("mainly informational", any 6 bytes; tdslite sends zeros) |  |
| LGN-043 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.unused_parameters_have_zero_length` |
| LGN-044 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.unused_parameters_have_zero_length` |
| LGN-045 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.fixed_portion_is_the_71_layout_of_86_bytes` |
| LGN-046 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.fixed_portion_is_the_71_layout_of_86_bytes` |
| LGN-047 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.variable_data_does_not_overlap`<br>`c02_login7.cpp` `login7_msg.nothing_follows_the_referenced_data` |
| LGN-048 | 2.2.6.4 FeatureExt table | login | test | `c02_login7.cpp` `login7_msg.nothing_follows_the_referenced_data` |
| LGN-049 | 2.2.6.4 Login Data Validation Rules | login | test | `c02_login7.cpp` `login7_msg.strings_at_the_128_character_limit_are_sent`<br>`c02_login7.cpp` `login7_msg.strings_over_128_characters_are_not_sent` |
| LGN-050 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.names_are_sent_verbatim` |
| LGN-051 | 2.2.6.4 | login | test | `c00_harness_selftest.cpp` `harness_selftest.password_obfuscation_round_trips`<br>`c02_login7.cpp` `login7_msg.password_is_obfuscated`<br>`c02_login7.cpp` `login7_msg.non_ascii_password_is_obfuscated_utf16` |
| LGN-052 | 2.2.6.4 | login | test | `c02_login7.cpp` `login7_msg.strings_are_ucs2_with_character_counts_in_table_order` |
| PRL-001 | 2.2.6.5 | login | test | `c02b_prelogin.cpp` `prelogin.prelogin_is_the_first_message` (DEV-PRELOGIN)<br>`c02b_prelogin.cpp` `prelogin.login_follows_a_response_parsed_by_offset` (DEV-PRELOGIN) |
| PRL-002 | 2.2.6.5 | login | n/a: optional feature tdslite does not implement: TDS 7.x encryption (TLS inside PRELOGIN) |  |
| PRL-003 | 2.2.6.5 | login | test | `c02b_prelogin.cpp` `prelogin.option_table_is_well_formed` (DEV-PRELOGIN) |
| PRL-004 | 2.2.6.5 | login | test | `c02b_prelogin.cpp` `prelogin.option_table_is_well_formed` (DEV-PRELOGIN)<br>`c02b_prelogin.cpp` `prelogin.login_follows_a_response_parsed_by_offset` (DEV-PRELOGIN) |
| PRL-005 | 2.2.6.5 Notes | login | test | `c02b_prelogin.cpp` `prelogin.version_is_the_first_option` (DEV-PRELOGIN) |
| PRL-006 | 2.2.6.5 Notes | login | test | `c02b_prelogin.cpp` `prelogin.option_table_is_well_formed` (DEV-PRELOGIN)<br>`c02b_prelogin.cpp` `prelogin.malformed_responses_close_the_connection` (DEV-PRELOGIN) |
| PRL-007 | 2.2.6.5 | login | test | `c02b_prelogin.cpp` `prelogin.version_is_the_first_option` (DEV-PRELOGIN)<br>`c02b_prelogin.cpp` `prelogin.malformed_responses_close_the_connection` (DEV-PRELOGIN) |
| PRL-008 | 2.2.6.5 | login | n/a: informative (pseudo-code for building UL_VERSION; PRL-007 states the wire format) |  |
| PRL-009 | 2.2.6.5 | login | test | `c02b_prelogin.cpp` `prelogin.encryption_option_announces_no_encryption` (DEV-PRELOGIN)<br>`c02b_prelogin.cpp` `prelogin.malformed_responses_close_the_connection` (DEV-PRELOGIN) |
| PRL-010 | 2.2.6.5 Encryption | login | test | `c02b_prelogin.cpp` `prelogin.encryption_option_announces_no_encryption` (DEV-PRELOGIN) |
| PRL-011 | 2.2.6.5 | login | test | `c02b_prelogin.cpp` `prelogin.encryption_option_announces_no_encryption` (DEV-PRELOGIN) |
| PRL-012 | 2.2.6.5 | login | test | `c02b_prelogin.cpp` `prelogin.server_requiring_encryption_stops_the_login` (DEV-PRELOGIN) |
| PRL-013 | 2.2.6.5 | login | test | `c02b_prelogin.cpp` `prelogin.encryption_option_announces_no_encryption` (DEV-PRELOGIN) |
| PRL-014 | 2.2.6.5 | login | n/a: optional feature tdslite does not implement: TDS 7.x encryption (TLS inside PRELOGIN) |  |
| PRL-015 | 2.2.6.5 Notes | login | test | `c02b_prelogin.cpp` `prelogin.prelogin_is_the_first_message` (DEV-PRELOGIN) |
| PRL-016 | 2.2.6.5 | login | n/a: not in TDS 7.1 (TDS 8.0) |  |
| PRL-017 | 2.2.6.5 | login | test | `c02b_prelogin.cpp` `prelogin.optional_options_are_well_formed_and_not_from_later_versions` (DEV-PRELOGIN) |
| PRL-018 | 2.2.6.5 Instance Name | login | test | `c02b_prelogin.cpp` `prelogin.instance_mismatch_terminates_the_connection` (DEV-PRELOGIN) |
| PRL-019 | 2.2.6.5 | login | test | `c02b_prelogin.cpp` `prelogin.optional_options_are_well_formed_and_not_from_later_versions` (DEV-PRELOGIN)<br>`c02b_prelogin.cpp` `prelogin.login_follows_a_response_parsed_by_offset` (DEV-PRELOGIN) |
| PRL-020 | 2.2.6.5 | login | test | `c02b_prelogin.cpp` `prelogin.optional_options_are_well_formed_and_not_from_later_versions` (DEV-PRELOGIN)<br>`c02b_prelogin.cpp` `prelogin.mars_on_in_the_response_does_not_start_smp` (DEV-PRELOGIN) |
| PRL-021 | 2.2.6.5 | login | n/a: not in TDS 7.1 (TRACEID data includes ACTIVITYID, introduced in TDS 7.4) |  |
| PRL-022 | 2.2.6.5 | login | test | `c02b_prelogin.cpp` `prelogin.optional_options_are_well_formed_and_not_from_later_versions` (DEV-PRELOGIN)<br>`c02b_prelogin.cpp` `prelogin.login_follows_a_response_parsed_by_offset` (DEV-PRELOGIN) |
| PRL-023 | 2.2.6.5 | login | test | `c02b_prelogin.cpp` `prelogin.optional_options_are_well_formed_and_not_from_later_versions` (DEV-PRELOGIN) |
| PRL-024 | 2.2.6.5 | login | test | `c02b_prelogin.cpp` `prelogin.option_table_is_well_formed` (DEV-PRELOGIN) |
| PRL-025 | 2.2.6.5 | login | test | `c02b_prelogin.cpp` `prelogin.malformed_responses_close_the_connection` (DEV-PRELOGIN) |
| TOK-LACK-001 | 2.2.7.14 | login | test | `c03_login_response.cpp` `login_response.minimal_response_loginack_and_done`<br>`c03_login_response.cpp` `login_response.loginack_fields_are_parsed_and_the_stream_stays_in_sync`<br>`c03_login_response.cpp` `login_response.loginack_split_at_every_byte` |
| TOK-LACK-002 | 2.2.7.14 | login | test | `c03_login_response.cpp` `login_response.loginack_length_is_authoritative`<br>`c03_login_response.cpp` `login_response.loginack_shorter_than_its_fields_is_not_an_acknowledgement` |
| TOK-LACK-003 | 2.2.7.14 | login | test | `c03_login_response.cpp` `login_response.both_interface_values_are_accepted` |
| TOK-LACK-004 | 2.2.7.14 | login | test | `c03_login_response.cpp` `login_response.rev1_loginack_version_is_accepted`<br>`c03_login_response.cpp` `login_response.plain_71_loginack_version_is_accepted` |
| TOK-LACK-005 | 2.2.7.14 | login | test | `c03_login_response.cpp` `login_response.loginack_with_empty_program_name`<br>`c03_login_response.cpp` `login_response.loginack_fields_are_parsed_and_the_stream_stays_in_sync` |
| TOK-LACK-006 | 2.2.6.8/2.2.7.22 context | login | n/a: optional feature tdslite does not implement: integrated authentication (SSPI) |  |
| VER-001 | 1.7 | packets | test | `c01_packets.cpp` `packets.login7_negotiates_tds_7_1_revision_1` |
| VER-002 | 1.7 | packets | n/a: informative (rule for reading the version annotations; applied throughout the catalog) |  |
| VER-003 | 1.7 | packets | test | `c01_packets.cpp` `packets.first_bytes_are_a_tds_packet_not_a_tls_handshake` |
| VER-004 | 1.7 | packets | test | `c01_packets.cpp` `packets.encryption_is_negotiated_in_prelogin` (DEV-PRELOGIN) |
| VER-005 | 1.9 | packets | test | `c01_packets.cpp` `packets.default_port_is_1433` |
| PKT-001 | 2.2.3 | packets | test | `c01_packets.cpp` `packets.large_batch_is_split_into_packets_of_the_negotiated_size`<br>`c01_packets.cpp` `packets.login7_is_split_when_larger_than_the_requested_packet_size`<br>`c01_packets.cpp` `packets.response_spanning_many_packets_is_reassembled` |
| PKT-002 | 2.2.3 | packets | test | `c01_packets.cpp` `packets.envchange_packet_size_applies_from_the_next_message`<br>`c01_packets.cpp` `packets.larger_negotiated_packet_size_is_used`<br>`c01_packets.cpp` `packets.odd_negotiated_packet_size_splits_inside_a_character`<br>`c01_packets.cpp` `packets.login7_is_split_when_larger_than_the_requested_packet_size` |
| PKT-003 | 2.2.3 | packets | n/a: not in TDS 7.1 (introduced in 7.3); checked as an advisory | `c01_packets.cpp` `packets.large_batch_is_split_into_packets_of_the_negotiated_size` |
| PKT-004 | 2.2.3 | packets | test | `c01_packets.cpp` `packets.each_packet_is_written_as_one_unit`<br>`c01_packets.cpp` `packets.response_delivered_one_byte_at_a_time` |
| HDR-001 | 2.2.3.1 | packets | test | `c01_packets.cpp` `packets.response_packet_with_length_below_header_size_is_rejected` |
| HDR-002 | 2.2.3.1.1 | packets | test | `c01_packets.cpp` `packets.login7_uses_packet_type_16`<br>`c01_packets.cpp` `packets.sql_batch_uses_packet_type_1`<br>`c01_packets.cpp` `packets.rpc_uses_packet_type_3` |
| HDR-003 | 2.2.3.1.1 | packets | test | `c01_packets.cpp` `packets.unexpected_server_packet_type_disconnects` (DEV-UNEXPECTED-TYPE)<br>`c01_packets.cpp` `packets.unknown_server_packet_type_disconnects` (DEV-UNEXPECTED-TYPE) |
| HDR-004 | 2.2.3.1.1 | packets | test | `c01_packets.cpp` `packets.login7_uses_packet_type_16`<br>`c01_packets.cpp` `packets.sql_batch_uses_packet_type_1`<br>`c01_packets.cpp` `packets.rpc_uses_packet_type_3` |
| HDR-005 | 2.2.3.1.2 | packets | test | `c01_packets.cpp` `packets.single_packet_message_has_eom_and_exact_length`<br>`c01_packets.cpp` `packets.status_of_every_client_packet_is_normal_or_eom_only`<br>`c01_packets.cpp` `packets.non_final_server_packet_with_unused_status_bits_is_not_eom`<br>`c01_packets.cpp` `packets.response_spanning_many_packets_is_reassembled` |
| HDR-006 | 2.2.3.1.2 | packets | test | `c01_packets.cpp` `packets.status_of_every_client_packet_is_normal_or_eom_only` |
| HDR-007 | 2.2.3.1.2 | packets | test | `c01_packets.cpp` `packets.status_of_every_client_packet_is_normal_or_eom_only` |
| HDR-008 | 2.2.3.1.2 | packets | test | `c01_packets.cpp` `packets.status_of_every_client_packet_is_normal_or_eom_only` |
| HDR-009 | 2.2.3.1.2 | packets | test | `c01_packets.cpp` `packets.status_of_every_client_packet_is_normal_or_eom_only`<br>`c01_packets.cpp` `packets.undefined_status_bits_from_server_are_ignored`<br>`c01_packets.cpp` `packets.non_final_server_packet_with_unused_status_bits_is_not_eom` |
| HDR-010 | 2.2.3.1.3 | packets | test | `c01_packets.cpp` `packets.single_packet_message_has_eom_and_exact_length`<br>`c01_packets.cpp` `packets.header_is_big_endian_and_payload_little_endian`<br>`c01_packets.cpp` `packets.response_spanning_many_packets_is_reassembled` |
| HDR-011 | 2.2.3.1.3 | packets | test | `c01_packets.cpp` `packets.login7_is_split_when_larger_than_the_requested_packet_size`<br>`c01_packets.cpp` `packets.requested_packet_size_defaults_to_4096`<br>`c01_packets.cpp` `packets.negotiated_packet_size_above_32767_is_not_used`<br>`c01_packets.cpp` `packets.short_final_server_packet_is_accepted`<br>`c02_login7.cpp` `login7_msg.requested_packet_size_is_within_the_valid_range` |
| HDR-012 | 2.2.3.1.3 | packets | n/a: not in TDS 7.1 (introduced in 7.3); checked as an advisory |  |
| HDR-013 | 2.2.3.1.4 | packets | test | `c01_packets.cpp` `packets.spid_is_zero_and_window_is_zero`<br>`c01_packets.cpp` `packets.server_spid_packetid_and_window_values_are_not_validated` |
| HDR-014 | 2.2.3.1.5 | packets | test | `c01_packets.cpp` `packets.server_spid_packetid_and_window_values_are_not_validated`<br>`c01_packets.cpp` `packets.packet_id_increments_within_a_message` (DEV-PACKETID)<br>`c01_packets.cpp` `packets_big_buffer.packet_id_wraps_modulo_256` (DEV-PACKETID) |
| HDR-015 | 2.2.3.1.6 | packets | test | `c01_packets.cpp` `packets.spid_is_zero_and_window_is_zero`<br>`c01_packets.cpp` `packets.server_spid_packetid_and_window_values_are_not_validated` |
| HDR-016 | 2.2.3.2 | packets | test | `c01_packets.cpp` `packets.large_batch_is_split_into_packets_of_the_negotiated_size`<br>`c01_packets.cpp` `packets.message_of_exactly_the_maximum_packet_data_size_is_one_packet`<br>`c01_packets.cpp` `packets.packet_id_increments_within_a_message` (DEV-PACKETID)<br>`c01_packets.cpp` `packets.odd_negotiated_packet_size_splits_inside_a_character`<br>`c01_packets.cpp` `packets.response_spanning_many_packets_is_reassembled`<br>`c03_login_response.cpp` `login_response.login_response_with_many_messages_across_small_packets`<br>`c03_login_response.cpp` `login_response.loginack_split_at_every_byte` |
| HDR-017 | 2.2.3.1.1 | packets | test | `c01_packets.cpp` `packets.first_bytes_are_a_tds_packet_not_a_tls_handshake`<br>`c01_packets.cpp` `packets.no_login7_on_a_logged_in_connection` |
| GRM-001 | 2.2.5.1 | packets | test | `c01_packets.cpp` `packets.header_is_big_endian_and_payload_little_endian` |
| GRM-002 | 2.2.5.1 | packets | n/a: informative (type definitions; every field built from them is tested under its own entry) |  |
| GRM-003 | 2.2.5.1 | packets | n/a: informative (definitions; NULL encodings are tested under the DT/VAL entries) |  |
| GRM-004 | 2.2.5.1 | packets | test | `c01_packets.cpp` `packets.reserved_bits_are_sent_as_zero_and_ignored_on_receipt` |
| GRM-005 | 2.2.5.1 | packets | test | `c01_packets.cpp` `packets.ucs2_surrogate_pairs_pass_through_unchanged` |
| GRM-006 | 2.2.5.1.1 | packets | test | `c01_packets.cpp` `packets.sixteen_bit_flags_are_little_endian_lsb_first` |
| APXA-001 | notes <1> | packets | test | `c01_packets.cpp` `packets.login7_negotiates_tds_7_1_revision_1`<br>`c01_packets.cpp` `packets.both_71_loginack_version_forms_are_accepted`<br>`c02_login7.cpp` `login7_msg.tds_version_is_7_1_revision_1` |
| APXA-002 | note <44> | packets | test | `c01_packets.cpp` `packets.done_row_count_is_a_long_for_71_clients`<br>`c03_login_response.cpp` `login_response.done_in_login_response_has_a_4_byte_row_count` |
| APXA-003 | note <7> | packets | test | `c01_packets.cpp` `packets.packet_id_increments_within_a_message` (DEV-PACKETID) |
| APXA-004 | notes <11>, <13>, <15> | packets | n/a: informative (cross-reference; the requirements are DT-001, VAR-003 and AHD-003 in the datatypes and requests areas) |  |
| APXA-005 | notes <36>, <41> | packets | n/a: optional feature tdslite does not implement: RPC fNoMetaData |  |
| APXA-006 | notes <18>, <19> | packets | test | `c01_packets.cpp` `packets.login7_option_flags_declare_little_endian_and_ieee_floats` |
| APXA-007 | notes <49>, <50> | packets | test | `c01_packets.cpp` `packets.severity_0_is_informational_and_11_is_an_error` |
| APXA-008 | note <63> footnote | packets | n/a: not in TDS 7.1 (NBCROW and fSparseColumnSet are 7.3) |  |
| APXB-001 | note <1> | packets | n/a: informative (product/version mapping; version values tested under VER-001, APXA-001) |  |
| APXB-002 | notes <17>, <63> | packets | n/a: informative (cross-reference to LGN-008, login area; see also APXA-001) |  |
| APXB-003 | notes <18>-<22> | packets | n/a: informative (cross-reference to the LGN entries, login area) |  |
| APXB-004 | notes <23>-<31> | packets | n/a: not in TDS 7.1 (FEATUREEXT introduced in 7.4) |  |
| APXB-005 | notes <32>-<35> | packets | n/a: server-only (SQL Server PRELOGIN handling) |  |
| APXB-006 | notes <36>, <37> | packets | n/a: optional feature tdslite does not implement: RPC fNoMetaData; EnclavePackage is not in TDS 7.1 |  |
| APXB-007 | notes <64>, <65> | packets | n/a: informative (cross-reference to STM-004, statemachine area) |  |
| APXB-008 | note <7> | packets | test | `c01_packets.cpp` `packets.packet_id_increments_within_a_message` (DEV-PACKETID) |
| TRN-001 | 2.1 | requests | test | `c04_sqlbatch.cpp` `sqlbatch.response_arriving_one_byte_at_a_time_is_reassembled` |
| TRN-002 | 2.1 | requests | test | `c04_sqlbatch.cpp` `sqlbatch.every_transport_write_is_exactly_one_tds_packet` |
| TRN-003 | 2.1 | requests | n/a: informative (VIA transport; tdslite runs over TCP, optionally TLS) |  |
| TRN-004 | 2.1 | requests | test | `c04_sqlbatch.cpp` `sqlbatch.no_smp_or_mars_framing_is_ever_sent` |
| AHD-001 | 2.2.5.3 | requests | test | `c04_sqlbatch.cpp` `sqlbatch.select_1_is_exactly_its_ucs2_text_in_one_packet`<br>`c05_rpc.cpp` `rpc.executesql_request_byte_for_byte` |
| AHD-002 | 2.2.5.3 | requests | test | `c04_sqlbatch.cpp` `sqlbatch.batch_spanning_several_packets` |
| AHD-003 | 2.2.5.3.1 | requests | n/a: not in TDS 7.1 (introduced in 7.2; note <11>: not supported by SQL Server 2000) |  |
| AHD-004 | 2.2.5.3.2 | requests | n/a: not in TDS 7.1 (Transaction Descriptor header introduced in 7.2) |  |
| AHD-005 | 2.2.5.3.3 | requests | test | `c04_sqlbatch.cpp` `sqlbatch.select_1_is_exactly_its_ucs2_text_in_one_packet`<br>`c05b_rpc_param_types.cpp` `rpc_types.no_type_newer_than_71_is_ever_sent` |
| TVP-001 | 2.2.5.5.5 | requests | test | `c05b_rpc_param_types.cpp` `rpc_types.no_type_newer_than_71_is_ever_sent` |
| BLK-001 | 2.2.6.1 | requests | untestable: tdslite offers no bulk load API, so no such message reaches the wire to check. The missing support is deviation DEV-UPPER-EVENTS (test sequencing.bulk_load_and_transaction_manager_requests) |  |
| BLK-002 | 2.2.6.1 | requests | untestable: tdslite offers no bulk load API, so no such message reaches the wire to check. The missing support is deviation DEV-UPPER-EVENTS (test sequencing.bulk_load_and_transaction_manager_requests) |  |
| BLK-003 | 2.2.6.1 | requests | untestable: tdslite offers no bulk load API, so no such message reaches the wire to check. The missing support is deviation DEV-UPPER-EVENTS (test sequencing.bulk_load_and_transaction_manager_requests) |  |
| BLK-004 | 2.2.6.2 | requests | untestable: tdslite offers no bulk load API, so no such message reaches the wire to check. The missing support is deviation DEV-UPPER-EVENTS (test sequencing.bulk_load_and_transaction_manager_requests) |  |
| RPC-001 | 2.2.6.6 | requests | test | `c05_rpc.cpp` `rpc.executesql_request_byte_for_byte`<br>`c05_rpc.cpp` `rpc.rpc_and_sql_batches_are_separate_messages`<br>`c05_rpc.cpp` `rpc.rpc_spanning_several_packets` |
| RPC-002 | 2.2.6.6 | requests | test | `c05_rpc.cpp` `rpc.executesql_request_byte_for_byte`<br>`c05_rpc.cpp` `rpc.only_the_procid_form_of_name_len_proc_id_is_used` |
| RPC-003 | 2.2.6.6 | requests | test | `c05_rpc.cpp` `rpc.only_the_procid_form_of_name_len_proc_id_is_used` |
| RPC-004 | 2.2.6.6 | requests | test | `c05_rpc.cpp` `rpc.executesql_request_byte_for_byte`<br>`c05_rpc.cpp` `rpc.only_the_procid_form_of_name_len_proc_id_is_used`<br>`c05_rpc.cpp` `rpc.unsupported_procid_mode_is_refused_before_anything_is_sent` |
| RPC-005 | 2.2.6.6 | requests | test | `c05_rpc.cpp` `rpc.executesql_request_byte_for_byte`<br>`c05_rpc.cpp` `rpc.option_flags_are_zero` |
| RPC-006 | 2.2.6.6 | requests | test | `c05_rpc.cpp` `rpc.option_flags_are_zero`<br>`c05_rpc.cpp` `rpc.unrequested_nometadata_result_is_not_misparsed` |
| RPC-007 | 2.2.6.6 | requests | test | `c05_rpc.cpp` `rpc.executesql_request_byte_for_byte`<br>`c05_rpc.cpp` `rpc.status_flags_are_zero_for_every_parameter` |
| RPC-008 | 2.2.6.6 | requests | test | `c05_rpc.cpp` `rpc.executesql_request_byte_for_byte`<br>`c05_rpc.cpp` `rpc.executesql_statement_and_declarations_are_nvarchar_4000`<br>`c05b_rpc_param_types.cpp` `rpc_types.bytelen_types_value_encoding`<br>`c05b_rpc_param_types.cpp` `rpc_types.ushortlen_character_and_binary_types` |
| RPC-009 | 2.2.6.6 | requests | test | `c05_rpc.cpp` `rpc.executesql_request_byte_for_byte`<br>`c05_rpc.cpp` `rpc.parameters_follow_each_other_without_a_count_and_nothing_trails_them` |
| RPC-010 | 2.2.6.6 | requests | test | `c05b_rpc_param_types.cpp` `rpc_types.no_type_newer_than_71_is_ever_sent` |
| RPC-011 | 2.2.6.6 | requests | test | `c05_rpc.cpp` `rpc.option_flags_are_zero`<br>`c05_rpc.cpp` `rpc.status_flags_are_zero_for_every_parameter` |
| RPC-012 | 2.2.6.6 | requests | test | `c05_rpc.cpp` `rpc.parameters_follow_each_other_without_a_count_and_nothing_trails_them` |
| RPC-013 | 2.2.6.6 | requests | test | `c05_rpc.cpp` `rpc.executesql_request_byte_for_byte`<br>`c05_rpc.cpp` `rpc.rpc_spanning_several_packets` |
| RPC-014 | 2.2.6.6 | requests | test | `c05_rpc.cpp` `rpc.executesql_request_byte_for_byte`<br>`c05_rpc.cpp` `rpc.parameters_follow_each_other_without_a_count_and_nothing_trails_them` |
| RPC-015 | 2.2.6.6 | requests | test | `c05_rpc.cpp` `rpc.parameters_follow_each_other_without_a_count_and_nothing_trails_them` |
| RPC-016 | 2.2.6.6 | requests | test | `c05_rpc.cpp` `rpc.response_with_result_set_returnstatus_and_doneproc` |
| BAT-001 | 2.2.6.7 | requests | test | `c04_sqlbatch.cpp` `sqlbatch.select_1_is_exactly_its_ucs2_text_in_one_packet`<br>`c04_sqlbatch.cpp` `sqlbatch.empty_batch_is_one_empty_packet` |
| BAT-002 | 2.2.6.7 | requests | test | `c04_sqlbatch.cpp` `sqlbatch.select_1_is_exactly_its_ucs2_text_in_one_packet` |
| BAT-003 | 2.2.5.2.1 | requests | test | `c04_sqlbatch.cpp` `sqlbatch.select_1_is_exactly_its_ucs2_text_in_one_packet`<br>`c04_sqlbatch.cpp` `sqlbatch.non_ascii_text_is_sent_as_utf16le_code_units`<br>`c04_sqlbatch.cpp` `sqlbatch.text_has_no_terminator_and_no_length_prefix`<br>`c04_sqlbatch.cpp` `sqlbatch.empty_batch_is_one_empty_packet` |
| BAT-004 | 2.2.1.4 | requests | test | `c04_sqlbatch.cpp` `sqlbatch.batch_spanning_several_packets` |
| BAT-005 | 2.2.5.3 | requests | n/a: not in TDS 7.1 (ALL_HEADERS introduced in 7.2) |  |
| AHD-006 | 2.2.5.3 | requests | test | `c04_sqlbatch.cpp` `sqlbatch.select_1_is_exactly_its_ucs2_text_in_one_packet`<br>`c05_rpc.cpp` `rpc.executesql_request_byte_for_byte` |
| RPC-017 | 2.2.6.6 | requests | test | `c05_rpc.cpp` `rpc.option_flags_are_zero` |
| RPC-018 | 2.2.6.6 ParameterData | requests | test | `c05_rpc.cpp` `rpc.executesql_statement_and_declarations_are_nvarchar_4000`<br>`c05_rpc.cpp` `rpc.statement_of_4000_characters_fits_and_4001_is_refused`<br>`c05_rpc.cpp` `rpc.values_longer_than_8000_bytes_are_refused`<br>`c05b_rpc_param_types.cpp` `rpc_types.bytelen_types_value_encoding`<br>`c05b_rpc_param_types.cpp` `rpc_types.ushortlen_character_and_binary_types`<br>`c05b_rpc_param_types.cpp` `rpc_types.declared_length_is_never_shorter_than_the_value` |
| TMR-001 | 2.2.6.9 | requests | untestable: tdslite offers no Transaction Manager request API, so no such message reaches the wire to check. The missing support is deviation DEV-UPPER-EVENTS (test sequencing.bulk_load_and_transaction_manager_requests) |  |
| TMR-002 | 2.2.6.9 | requests | untestable: tdslite offers no Transaction Manager request API, so no such message reaches the wire to check. The missing support is deviation DEV-UPPER-EVENTS (test sequencing.bulk_load_and_transaction_manager_requests) |  |
| TMR-003 | 2.2.6.9 | requests | untestable: tdslite offers no Transaction Manager request API, so no such message reaches the wire to check. The missing support is deviation DEV-UPPER-EVENTS (test sequencing.bulk_load_and_transaction_manager_requests) |  |
| TMR-004 | 2.2.6.9 | requests | n/a: server-only |  |
| SSPM-001 | 2.2.6.8 | requests | n/a: optional feature tdslite does not implement: integrated (SSPI) authentication. tdslite logs in with SQL authentication only (fIntSecurity = 0, checked by the login area). |  |
| SSPM-002 | 2.2.6.8 | requests | n/a: optional feature tdslite does not implement: integrated (SSPI) authentication |  |
| MSG-001 | 2.2 | sequencing | test | `c08_sequencing.cpp` `sequencing.sql_text_is_unicode_and_lengths_count_characters` |
| MSG-002 | 2.2.1.4 | sequencing | test | `c08_sequencing.cpp` `sequencing.sql_batch_spans_packets` |
| MSG-003 | 2.2.1.5 | sequencing | test | `c08_sequencing.cpp` `sequencing.bulk_load_and_transaction_manager_requests` (DEV-UPPER-EVENTS) |
| MSG-004 | 2.2.1.6 | sequencing | test | `c08_sequencing.cpp` `sequencing.rpc_is_a_separate_message` |
| MSG-005 | 2.2.1.7 | sequencing | test | `c08_sequencing.cpp` `sequencing.request_timeout_sends_attention_and_discards_until_acknowledged` (DEV-ATTENTION) |
| MSG-006 | 2.2.1.7 | sequencing | test | `c08_sequencing.cpp` `sequencing.request_timeout_sends_attention_and_discards_until_acknowledged` (DEV-ATTENTION) |
| MSG-007 | 2.2.1.7 | sequencing | n/a: optional feature tdslite does not implement: cancelling a request while it is being sent (tdslite always sends a request whole; a failed send closes the connection) |  |
| MSG-008 | 2.2.1.8 | sequencing | test | `c08_sequencing.cpp` `sequencing.bulk_load_and_transaction_manager_requests` (DEV-UPPER-EVENTS) |
| MSG-009 | 2.2.1.3 / 2.2.2.3 | sequencing | n/a: not in TDS 7.1 (FEDAUTH introduced in 7.4; not supported by SQL Server, note <4>) |  |
| SRV-001 | 2.2.2.1 | sequencing | test | `c08_sequencing.cpp` `sequencing.prelogin_response_is_a_tokenless_stream` (DEV-PRELOGIN) |
| SRV-002 | 2.2.2.2 | sequencing | test | `c08_sequencing.cpp` `sequencing.login_response_composition` |
| SRV-003 | 2.2.2.2 | sequencing | test | `c08_sequencing.cpp` `sequencing.failed_login_reports_the_server_error` |
| SRV-004 | 2.2.2.4 | sequencing | test | `c08_sequencing.cpp` `sequencing.warnings_and_messages_may_precede_and_interleave_row_data`<br>`c08_sequencing.cpp` `sequencing.row_without_colmetadata_is_invalid` |
| SRV-005 | 2.2.2.5 | sequencing | test | `c08_sequencing.cpp` `sequencing.procedure_completion_and_return_status` |
| SRV-006 | 2.2.2.6 | sequencing | test | `c08_sequencing.cpp` `sequencing.procedure_response_is_the_same_for_sql_batch_and_rpc`<br>`c08_sequencing.cpp` `sequencing.returnvalue_tokens_have_no_length_field` (DEV-RETURNVALUE) |
| SRV-007 | 2.2.2.7 | sequencing | test | `c08_sequencing.cpp` `sequencing.batch_results_example_4_19_1` |
| SRV-008 | 2.2.2.7 | sequencing | test | `c08_sequencing.cpp` `sequencing.procedure_completion_and_return_status` |
| SRV-009 | 2.2.2.9 | sequencing | test | `c08_sequencing.cpp` `sequencing.request_timeout_sends_attention_and_discards_until_acknowledged` (DEV-ATTENTION) |
| SRV-010 | 2.2.2.8 | sequencing | test | `c08_sequencing.cpp` `sequencing.warnings_and_messages_may_precede_and_interleave_row_data`<br>`c08_sequencing.cpp` `sequencing.rpc_response_with_error_reports_server_error` |
| ATN-001 | 4.10 | sequencing | test | `c08_sequencing.cpp` `sequencing.request_timeout_sends_attention_and_discards_until_acknowledged` (DEV-ATTENTION) |
| ATN-002 | 2.2.1.7 | sequencing | test | `c08_sequencing.cpp` `sequencing.request_timeout_sends_attention_and_discards_until_acknowledged` (DEV-ATTENTION) |
| ATN-003 | 2.2.1.7 | sequencing | test | `c08_sequencing.cpp` `sequencing.request_timeout_sends_attention_and_discards_until_acknowledged` (DEV-ATTENTION) |
| ATN-004 | 2.2.1.7 | sequencing | n/a: optional feature tdslite does not implement: cancelling a request while it is being sent (tdslite always sends a request whole; a failed send closes the connection) |  |
| ATN-005 | 2.2.4.3 | sequencing | test | `c08_sequencing.cpp` `sequencing.request_timeout_sends_attention_and_discards_until_acknowledged` (DEV-ATTENTION) |
| ATN-006 | 4.19.2 | sequencing | test | `c08_sequencing.cpp` `sequencing.request_timeout_sends_attention_and_discards_until_acknowledged` (DEV-ATTENTION) |
| ATN-007 | 4.19.1 | sequencing | test | `c08_sequencing.cpp` `sequencing.batch_results_example_4_19_1` |
| ATN-008 | <8> | sequencing | n/a: informative (pre-SQL Server 7.0 attention through a 1-byte out-of-band write; not TDS 7.x) |  |
| SEQ-001 | 2.2.2.2 Login Response | sequencing | test | `c03_login_response.cpp` `login_response.loginack_means_logged_in`<br>`c03_login_response.cpp` `login_response.minimal_response_loginack_and_done`<br>`c03_login_response.cpp` `login_response.login_response_with_many_messages_across_small_packets`<br>`c03_login_response.cpp` `login_response.initial_database_warning_with_init_db_warn_still_logs_in`<br>`c08_sequencing.cpp` `sequencing.login_response_composition` |
| SEQ-002 | 2.2.2.2 | sequencing | test | `c08_sequencing.cpp` `sequencing.login_response_composition` |
| SEQ-003 | 2.2.2.2 | sequencing | test | `c03_login_response.cpp` `login_response.minimal_response_loginack_and_done`<br>`c08_sequencing.cpp` `sequencing.login_without_final_done_is_not_successful` (DEV-LOGIN-NO-DONE)<br>`c08_sequencing.cpp` `sequencing.login_cut_after_loginack_is_not_successful` |
| SEQ-004 | 2.2.7.14 LOGINACK | sequencing | test | `c03_login_response.cpp` `login_response.no_loginack_means_login_failed`<br>`c03_login_response.cpp` `login_response.loginack_shorter_than_its_fields_is_not_an_acknowledgement`<br>`c03_login_response.cpp` `login_response.initial_database_failure_with_init_db_fatal_fails_the_login`<br>`c08_sequencing.cpp` `sequencing.failed_login_reports_the_server_error` |
| SEQ-005 | 3.2.5.4 | sequencing | test | `c03_login_response.cpp` `login_response.loginack_means_logged_in`<br>`c08_sequencing.cpp` `sequencing.login_response_composition` |
| SEQ-006 | 3.2.5.4 | sequencing | test | `c03_login_response.cpp` `login_response.requests_are_refused_after_a_failed_login`<br>`c03_login_response.cpp` `login_response.failed_login_closes_the_connection` (DEV-LOGIN-FAIL-CLOSE)<br>`c08_sequencing.cpp` `sequencing.failed_login_closes_the_connection` (DEV-LOGIN-FAIL-CLOSE) |
| SEQ-007 | Appendix A <44> on 2.2.7.6 | sequencing | test | `c03_login_response.cpp` `login_response.error_and_done_error_means_login_failed`<br>`c03_login_response.cpp` `login_response.done_in_login_response_has_a_4_byte_row_count`<br>`c08_sequencing.cpp` `sequencing.failed_login_reports_the_server_error` |
| SEQ-008 | 3.2.5 | sequencing | test | `c08_sequencing.cpp` `sequencing.invalid_response_is_reported_as_an_error`<br>`c08_sequencing.cpp` `sequencing.invalid_response_closes_the_connection` (DEV-INVALID-CLOSE) |
| SEQ-009 | 2.2.2.4 Row Data | sequencing | test | `c07_datatypes.cpp` `datatypes.second_result_set_replaces_the_metadata`<br>`c08_sequencing.cpp` `sequencing.row_without_colmetadata_is_invalid` |
| SEQ-010 | 2.2.2.5 Return Status | sequencing | test | `c08_sequencing.cpp` `sequencing.procedure_completion_and_return_status` |
| SEQ-011 | 2.2.2.6 Return Parameters | sequencing | test | `c08_sequencing.cpp` `sequencing.returnvalue_tokens_have_no_length_field` (DEV-RETURNVALUE) |
| SEQ-012 | 2.2.2.7 Response Completion | sequencing | test | `c08_sequencing.cpp` `sequencing.batch_results_example_4_19_1` |
| SEQ-013 | 2.2.2.7 | sequencing | test | `c08_sequencing.cpp` `sequencing.procedure_completion_and_return_status` |
| SEQ-014 | 2.2.2.9 Attention Acknowledgment | sequencing | test | `c08_sequencing.cpp` `sequencing.request_timeout_sends_attention_and_discards_until_acknowledged` (DEV-ATTENTION) |
| SEQ-015 | 2.2.1.7 Attention | sequencing | test | `c08_sequencing.cpp` `sequencing.request_timeout_sends_attention_and_discards_until_acknowledged` (DEV-ATTENTION) |
| SEQ-016 | 2.2.1.7 | sequencing | n/a: optional feature tdslite does not implement: cancelling a request while it is being sent (tdslite always sends a request whole; a failed send closes the connection) |  |
| SEQ-017 | 2.2.4.3 | sequencing | test | `c08_sequencing.cpp` `sequencing.request_timeout_sends_attention_and_discards_until_acknowledged` (DEV-ATTENTION) |
| SEQ-018 | 3.2.5.9 Sent Attention State | sequencing | test | `c08_sequencing.cpp` `sequencing.request_timeout_sends_attention_and_discards_until_acknowledged` (DEV-ATTENTION) |
| SEQ-019 | 4.19.2 | sequencing | test | `c08_sequencing.cpp` `sequencing.request_timeout_sends_attention_and_discards_until_acknowledged` (DEV-ATTENTION) |
| SEQ-020 | 3.2.5.8 | sequencing | test | `c08_sequencing.cpp` `sequencing.valid_response_returns_to_logged_in`<br>`c08_sequencing.cpp` `sequencing.invalid_response_is_reported_as_an_error`<br>`c08_sequencing.cpp` `sequencing.invalid_response_closes_the_connection` (DEV-INVALID-CLOSE)<br>`c08_sequencing.cpp` `sequencing.connection_lost_mid_response_is_reported_and_final` |
| SEQ-021 | 3.2.5.10 Routing Completed | sequencing | test | `c08_sequencing.cpp` `sequencing.routing_is_not_requested_and_an_unrequested_routing_envchange_is_skipped` |
| SEQ-022 | 3.3.5.9 | sequencing | n/a: server-only (and tdslite never sends an Attention) |  |
| SEQ-023 | 3.3.5.5 | sequencing | test | `c03_login_response.cpp` `login_response.error_and_done_error_means_login_failed`<br>`c08_sequencing.cpp` `sequencing.failed_login_reports_the_server_error` |
| SEQ-024 | 2.2.3.1.1 | sequencing | test | `c08_sequencing.cpp` `sequencing.unexpected_packet_type_disconnects` (DEV-UNEXPECTED-TYPE) |
| SEQ-025 | 4.19.1 | sequencing | test | `c08_sequencing.cpp` `sequencing.batch_results_example_4_19_1` |
| SEQ-026 | 2.2.4.3 | sequencing | test | `c08_sequencing.cpp` `sequencing.procedure_completion_and_return_status` |
| TOK-ALTM-001 | 2.2.7.1 | sequencing | test | `c08_sequencing.cpp` `sequencing.compute_results` (DEV-ALTMETADATA) |
| TOK-ALTM-002 | 2.2.7.1 | sequencing | test | `c08_sequencing.cpp` `sequencing.compute_by_with_several_compute_clauses` (DEV-ALTMETADATA)<br>`c08_sequencing.cpp` `sequencing.compute_tokens_out_of_place_are_invalid` |
| TOK-ALTM-003 | 2.2.7.1 | sequencing | test | `c08_sequencing.cpp` `sequencing.compute_results` (DEV-ALTMETADATA) |
| TOK-ALTM-004 | 2.2.7.1 | sequencing | test | `c08_sequencing.cpp` `sequencing.compute_by_with_several_compute_clauses` (DEV-ALTMETADATA) |
| TOK-ALTM-005 | 2.2.7.1 | sequencing | test | `c08_sequencing.cpp` `sequencing.compute_results` (DEV-ALTMETADATA) |
| TOK-ALTM-006 | 2.2.7.1 | sequencing | test | `c08_sequencing.cpp` `sequencing.compute_results` (DEV-ALTMETADATA) |
| TOK-ALTR-001 | 2.2.7.2 | sequencing | test | `c08_sequencing.cpp` `sequencing.compute_results` (DEV-ALTMETADATA) |
| TOK-ALTR-002 | 2.2.7.2 | sequencing | test | `c08_sequencing.cpp` `sequencing.compute_results` (DEV-ALTMETADATA)<br>`c08_sequencing.cpp` `sequencing.compute_tokens_out_of_place_are_invalid` |
| TOK-RV-001 | 2.2.7.19 | sequencing | test | `c08_sequencing.cpp` `sequencing.returnvalue_tokens_have_no_length_field` (DEV-RETURNVALUE) |
| TOK-RV-002 | 2.2.7.19 | sequencing | test | `c08_sequencing.cpp` `sequencing.returnvalue_tokens_have_no_length_field` (DEV-RETURNVALUE) |
| TOK-RV-003 | 2.2.7.19 | sequencing | test | `c08_sequencing.cpp` `sequencing.udf_called_as_rpc_returns_one_returnvalue` (DEV-RETURNVALUE) |
| TOK-RV-004 | 2.2.7.19 | sequencing | test | `c08_sequencing.cpp` `sequencing.returnvalue_tokens_have_no_length_field` (DEV-RETURNVALUE) |
| TOK-RV-005 | 2.2.7.19 | sequencing | test | `c08_sequencing.cpp` `sequencing.udf_called_as_rpc_returns_one_returnvalue` (DEV-RETURNVALUE) |
| TOK-RV-006 | 2.2.7.19 | sequencing | test | `c08_sequencing.cpp` `sequencing.returnvalue_tokens_have_no_length_field` (DEV-RETURNVALUE) |
| TOK-RV-007 | 2.2.7.19 | sequencing | test | `c08_sequencing.cpp` `sequencing.returnvalue_tokens_have_no_length_field` (DEV-RETURNVALUE) |
| TOK-ALTM-007 | 2.2.7.1 | sequencing | test | `c08_sequencing.cpp` `sequencing.compute_by_with_several_compute_clauses` (DEV-ALTMETADATA) |
| TOK-RV-008 | 2.2.7.19 | sequencing | test | `c08_sequencing.cpp` `sequencing.returnvalue_tokens_have_no_length_field` (DEV-RETURNVALUE) |
| TOK-RV-009 | 2.2.7.19 | sequencing | test | `c08_sequencing.cpp` `sequencing.returnvalue_tokens_have_no_length_field` (DEV-RETURNVALUE) |
| STM-001 | 3.1 | statemachine | test | `c04_sqlbatch.cpp` `sqlbatch.one_request_per_response`<br>`c08_sequencing.cpp` `sequencing.request_from_inside_a_callback_is_refused`<br>`c09_statemachine.cpp` `statemachine.one_complete_request_then_one_complete_response` |
| STM-002 | 3.1.7 | statemachine | test | `c03_login_response.cpp` `login_response.connection_lost_during_login_fails_the_login`<br>`c08_sequencing.cpp` `sequencing.connection_lost_mid_response_is_reported_and_final`<br>`c08_sequencing.cpp` `sequencing.server_closing_instead_of_responding_is_reported`<br>`c09_statemachine.cpp` `statemachine.connection_lost_mid_response_ends_the_session` |
| STM-003 | 3.2.1 | statemachine | n/a: informative: 3.2.1 says implementations need not follow the state model "as long as their external behavior is consistent"; the externally visible behaviour of each state is tested under STM-006 to STM-033. |  |
| STM-004 | 3.2.2 | statemachine | untestable: the timers live in the platform backends (per-operation socket/receive timeouts), outside network_io_base, and the fake server has no clock. Observation: socket and esp-idf backends default to 10 s per connection attempt and 30 s I/O; Arduino 30 s receive. The SHOULD default of 15 s for the whole connection establishment is not followed (10 s per TCP connect attempt, then the 30 s I/O timeout during login). |  |
| STM-005 | 3.2.2 | statemachine | untestable: socket options of the platform backends are not visible through network_io_base. Observation: no backend enables TCP keep-alive (grep: no SO_KEEPALIVE in src/tdslite-net), although the socket backend allows an infinite I/O timeout (set_socket_timeouts(..., 0) -> SO_RCVTIMEO 0), the case this SHOULD is about. |  |
| STM-006 | 3.2.4 | statemachine | test | `c03_login_response.cpp` `login_response.reconnect_starts_a_new_login`<br>`c08_sequencing.cpp` `sequencing.bulk_load_and_transaction_manager_requests` (DEV-UPPER-EVENTS)<br>`c09_statemachine.cpp` `statemachine.connection_open_and_client_requests_are_supported` |
| STM-007 | 3.2.4 | statemachine | test | `c02b_prelogin.cpp` `prelogin.prelogin_is_the_first_message` (DEV-PRELOGIN)<br>`c03_login_response.cpp` `login_response.reconnect_starts_a_new_login`<br>`c09_statemachine.cpp` `statemachine.connection_open_sends_prelogin_first` (DEV-PRELOGIN)<br>`c09_statemachine.cpp` `statemachine.connection_open_on_a_connected_driver_starts_a_new_connection` |
| STM-008 | 3.2.4 | statemachine | test | `c09_statemachine.cpp` `statemachine.client_request_outside_logged_in_sends_nothing`<br>`c09_statemachine.cpp` `statemachine.client_request_sends_exactly_the_requested_message` |
| STM-009 | 3.2.4 | statemachine | n/a: optional feature tdslite does not implement: Cancel Request (the SHOULD to support it is STM-006; the MUST to send Attention on request timeout is STM-030, DEV-ATTENTION). |  |
| STM-010 | 3.2.5 | statemachine | untestable: tdslite has no protocol-level timers; the backends arm a timeout per send/receive call, so none runs in Logged In or Final State. The fake server has no clock. |  |
| STM-011 | 3.2.5 | statemachine | test | `c08_sequencing.cpp` `sequencing.invalid_response_is_reported_as_an_error`<br>`c08_sequencing.cpp` `sequencing.invalid_response_closes_the_connection` (DEV-INVALID-CLOSE)<br>`c09_statemachine.cpp` `statemachine.structurally_invalid_response_is_reported_as_an_error`<br>`c09_statemachine.cpp` `statemachine.structurally_invalid_response_closes_the_connection` (DEV-INVALID-CLOSE) |
| STM-012 | 3.2.5 | statemachine | test | `c09_statemachine.cpp` `statemachine.only_table_response_packets_carry_a_response` |
| STM-013 | 3.2.5.1 | statemachine | n/a: not in TDS 7.1 (TDS 8.0 only) |  |
| STM-014 | 3.2.5.2 | statemachine | test | `c09_statemachine.cpp` `statemachine.connection_open_sends_prelogin_first` (DEV-PRELOGIN) |
| STM-015 | 3.2.5.2 | statemachine | test | `c09_statemachine.cpp` `statemachine.connection_open_sends_prelogin_first` (DEV-PRELOGIN)<br>`c09_statemachine.cpp` `statemachine.login7_is_sent_in_plaintext_without_encryption` |
| STM-016 | 3.2.5.2 | statemachine | n/a: optional feature tdslite does not implement: TDS 7.x encryption (the 7.1 path has no "encrypt required" option) |  |
| STM-017 | 3.2.5.2 | statemachine | test | `c09_statemachine.cpp` `statemachine.invalid_prelogin_response_closes_and_reports` (DEV-PRELOGIN) |
| STM-018 | 3.2.5.2 | statemachine | n/a: not in TDS 7.1 (introduced in 7.4: NONCEOPT) |  |
| STM-019 | 3.2.5.3 | statemachine | n/a: optional feature tdslite does not implement: TDS 7.x TLS/SSL encryption inside PRELOGIN |  |
| STM-020 | 3.2.5.4 | statemachine | n/a: not in TDS 7.1 (introduced in 7.4: federated authentication) |  |
| STM-021 | 3.2.5.4 | statemachine | test | `c09_statemachine.cpp` `statemachine.successful_login_enters_logged_in` |
| STM-022 | 3.2.5.4 | statemachine | n/a: server-only precondition: a server sends the Routing ENVCHANGE (type 20) to a 7.1-7.3 client only if fReadOnlyIntent is set in LOGIN7 (2.2.7.9), and tdslite never sets it (c02 login7_msg.type_flags_have_no_post_71_bits), so "Routing Completed" is unreachable. |  |
| STM-023 | 3.2.5.4 | statemachine | test | `c09_statemachine.cpp` `statemachine.failed_login_is_reported_with_the_server_error`<br>`c09_statemachine.cpp` `statemachine.failed_login_closes_the_connection` (DEV-LOGIN-FAIL-CLOSE) |
| STM-024 | 3.2.5.5 | statemachine | n/a: optional feature tdslite does not implement: integrated authentication (SSPI). tdslite sends fIntSecurity = 0, so this state is never entered. |  |
| STM-025 | 3.2.5.6 | statemachine | n/a: not in TDS 7.1 (introduced in 7.4: FEDAUTHINFO) |  |
| STM-026 | 3.2.5.7 | statemachine | test | `c08_sequencing.cpp` `sequencing.no_request_before_login`<br>`c09_statemachine.cpp` `statemachine.connection_lost_while_idle_is_detected_on_the_next_request` |
| STM-027 | 3.2.5.8 | statemachine | test | `c08_sequencing.cpp` `sequencing.valid_response_returns_to_logged_in`<br>`c09_statemachine.cpp` `statemachine.one_complete_request_then_one_complete_response`<br>`c09_statemachine.cpp` `statemachine.structurally_invalid_response_is_reported_as_an_error`<br>`c09_statemachine.cpp` `statemachine.structurally_invalid_response_closes_the_connection` (DEV-INVALID-CLOSE) |
| STM-028 | 3.2.5.9 | statemachine | test | `c08_sequencing.cpp` `sequencing.request_timeout_sends_attention_and_discards_until_acknowledged` (DEV-ATTENTION)<br>`c09_statemachine.cpp` `statemachine.request_timer_expiry_sends_attention_and_completes_on_its_ack` (DEV-ATTENTION) |
| STM-029 | 3.2.6 | statemachine | test | `c09_statemachine.cpp` `statemachine.connection_timer_expiry_closes_and_reports` |
| STM-030 | 3.2.6 | statemachine | test | `c08_sequencing.cpp` `sequencing.request_timeout_sends_attention_and_discards_until_acknowledged` (DEV-ATTENTION)<br>`c09_statemachine.cpp` `statemachine.request_timer_expiry_sends_attention_and_completes_on_its_ack` (DEV-ATTENTION) |
| STM-031 | 3.2.5.10 | statemachine | n/a: server-only precondition: a server sends the Routing ENVCHANGE (type 20) to a 7.1-7.3 client only if fReadOnlyIntent is set in LOGIN7 (2.2.7.9), and tdslite never sets it (c02 login7_msg.type_flags_have_no_post_71_bits), so "Routing Completed" is unreachable. |  |
| STM-032 | 3.2.5.11 | statemachine | test | `c09_statemachine.cpp` `statemachine.client_request_outside_logged_in_sends_nothing`<br>`c09_statemachine.cpp` `statemachine.connection_lost_mid_response_ends_the_session` |
| STM-033 | 3.2.7 | statemachine | test | `c08_sequencing.cpp` `sequencing.connection_failure_sends_nothing`<br>`c08_sequencing.cpp` `sequencing.connection_lost_mid_response_is_reported_and_final`<br>`c08_sequencing.cpp` `sequencing.server_closing_instead_of_responding_is_reported`<br>`c09_statemachine.cpp` `statemachine.connection_lost_mid_response_ends_the_session`<br>`c09_statemachine.cpp` `statemachine.server_killing_the_connection_mid_request_is_a_transport_error`<br>`c09_statemachine.cpp` `statemachine.connection_lost_while_idle_is_detected_on_the_next_request` |
| STM-034 | 3.3.3 | statemachine | n/a: server-only |  |
| STM-035 | 3.3.5.1 | statemachine | n/a: server-only (its client-side counterpart, PRELOGIN first, is STM-007 / DEV-PRELOGIN) |  |
| STM-036 | 3.3.5.1 | statemachine | n/a: not in TDS 7.1 (7.4 / 8.0) |  |
| STM-037 | 3.3.5.2 | statemachine | n/a: server-only (TLS negotiation) |  |
| STM-038 | 3.3.5.5 | statemachine | n/a: server-only (the happy-path stimulus every login test uses) |  |
| STM-039 | 3.3.5.5 | statemachine | test | `c09_statemachine.cpp` `statemachine.failed_login_is_reported_with_the_server_error` |
| STM-040 | 3.3.5.5 | statemachine | n/a: server-only (SSPI, not used by tdslite) |  |
| STM-041 | 3.3.5.5 FedAuth branches, 3.3.5.7 | statemachine | n/a: not in TDS 7.1 (introduced in 7.4: federated authentication) |  |
| STM-042 | 3.3.5.8 | statemachine | test | `c09_statemachine.cpp` `statemachine.post_login_client_messages_are_request_types` |
| STM-043 | 3.3.5.9 | statemachine | n/a: server-only (the client implication, a stray DONE_ATTN after a completed response, only arises for a client that sends Attention; see DEV-ATTENTION) |  |
| STM-044 | 3.3.5.10 | statemachine | n/a: server-only (routing is unreachable for tdslite, see STM-022) |  |
| STM-045 | 3.3.4 | statemachine | test | `c09_statemachine.cpp` `statemachine.server_killing_the_connection_mid_request_is_a_transport_error` |
| STM-046 | 3.3.2 | statemachine | n/a: server-only |  |
| STM-047 | 3.2.4 | statemachine | n/a: not in TDS 7.1 (MARS and SMP need TDS 7.2 or later) |  |
| STM-048 | 3.2.2 | statemachine | test | `c09_statemachine.cpp` `statemachine.connection_timer_expiry_closes_and_reports`<br>`c09_statemachine.cpp` `statemachine.request_timer_expiry_sends_attention_and_completes_on_its_ack` (DEV-ATTENTION) |
| TOK-001 | 2.2.4 | tokens | test | `c06_token_stream.cpp` `tokens.sql_batch_is_tokenless_and_its_response_is_a_token_stream` |
| TOK-002 | 2.2.4.1 | tokens | test | `c06_token_stream.cpp` `tokens.sql_batch_is_tokenless_and_its_response_is_a_token_stream` |
| TOK-003 | 2.2.4.2.1 | tokens | test | `c06_token_stream.cpp` `tokens.zero_length_class_row_is_sized_by_colmetadata` |
| TOK-004 | 2.2.4.2.1.1 | tokens | test | `c06_token_stream.cpp` `tokens.zero_length_class_row_is_sized_by_colmetadata` |
| TOK-005 | 2.2.4.2.1.2 | tokens | test | `c06_token_stream.cpp` `tokens.fixed_length_class_tokens_carry_their_size_in_the_token` |
| TOK-006 | 2.2.4.2.1.2 | tokens | test | `c06_token_stream.cpp` `tokens.fixed_length_types_have_a_one_byte_type_info` |
| TOK-007 | 2.2.4.2.1.3 | tokens | test | `c06_token_stream.cpp` `tokens.variable_length_tokens_the_client_does_not_use_are_skipped_by_length`<br>`c06_token_stream.cpp` `tokens.sspi_token_is_skipped_by_its_ushort_length` |
| TOK-008 | 2.2.4.2.1.3 | tokens | test | `c06_token_stream.cpp` `tokens.row_value_lengths_null_and_empty` |
| TOK-009 | 2.2.4.2.1.3 | tokens | test | `c06_token_stream.cpp` `tokens.row_value_lengths_null_and_empty`<br>`c06_token_stream.cpp` `tokens.text_length_above_2_gigabytes_is_rejected` (DEV-TEXT-LENGTH) |
| TOK-010 | 2.2.4.2.1.3 | tokens | test | `c06_token_stream.cpp` `tokens.row_value_lengths_null_and_empty` |
| TOK-011 | 2.2.4.2.1.3 | tokens | n/a: not in TDS 7.1 (introduced in TDS 7.4: DATACLASSIFICATION) |  |
| TOK-012 | 2.2.4.2.1.4 | tokens | test | `c06_token_stream.cpp` `tokens.colmetadata_count_is_a_ushort_column_count`<br>`c06_token_stream.cpp` `tokens.colmetadata_without_columns` |
| TOK-013 | 2.2.4.3 | tokens | test | `c06b_done_env_messages.cpp` `completion.a_batch_response_may_end_with_doneproc` |
| TOK-014 | 2.2.4.3 | tokens | test | `c09_statemachine.cpp` `statemachine.request_timer_expiry_sends_attention_and_completes_on_its_ack` (DEV-ATTENTION) |
| TKL-001 | 2.2.5.8 | tokens | test | `c06_token_stream.cpp` `tokens.every_71_server_token_in_one_response`<br>`c06_token_stream.cpp` `tokens.compute_result_tokens_of_a_71_server` (DEV-ALTMETADATA) |
| TKL-002 | 2.2.5.8 + 2.2.7.16 | tokens | test | `c06_token_stream.cpp` `tokens.fixed_length_class_tokens_carry_their_size_in_the_token`<br>`c06_token_stream.cpp` `tokens.offset_token_is_a_fixed_4_byte_token`<br>`c06_token_stream.cpp` `tokens.compute_result_tokens_of_a_71_server` (DEV-ALTMETADATA) |
| GEN-001 | 2.2.4.2 | tokens | test | `c06_token_stream.cpp` `tokens.sql_batch_is_tokenless_and_its_response_is_a_token_stream`<br>`c06_token_stream.cpp` `tokens.every_token_split_at_every_byte_boundary` |
| GEN-002 | 2.2.4.2.1 | tokens | test | `c06_token_stream.cpp` `tokens.zero_length_class_row_is_sized_by_colmetadata` |
| GEN-003 | 2.2.4.2.1.2 | tokens | test | `c06_token_stream.cpp` `tokens.fixed_length_class_tokens_carry_their_size_in_the_token` |
| GEN-004 | 2.2.4.2.1.3 | tokens | test | `c06_token_stream.cpp` `tokens.returnvalue_is_a_variable_length_class_token_without_a_length` (DEV-RETURNVALUE) |
| GEN-005 | 2.2.4.2.1.3 | tokens | test | `c06_token_stream.cpp` `tokens.row_value_lengths_null_and_empty` |
| GEN-006 | 2.2.4.2.1.4 | tokens | test | `c06_token_stream.cpp` `tokens.colmetadata_count_is_a_ushort_column_count` |
| GEN-007 | 2.2.5.1 FRESERVEDBIT | tokens | test | `c06_token_stream.cpp` `tokens.reserved_flag_bits_are_ignored` |
| GEN-008 | 2.2.5.1 Notes | tokens | test | `c06b_done_env_messages.cpp` `completion.done_row_count_is_4_bytes_in_71`<br>`c06b_done_env_messages.cpp` `completion.error_layout_has_a_ushort_line_number_in_71` |
| GEN-009 | 2.2.5.1.1 | tokens | test | `c06_token_stream.cpp` `tokens.flags_are_a_little_endian_ushort` |
| GEN-010 | 2.2.5.2 | tokens | test | `c06_token_stream.cpp` `tokens.column_names_are_b_varchar_in_characters`<br>`c06b_done_env_messages.cpp` `completion.envchange_types_of_71_are_parsed`<br>`c06b_done_env_messages.cpp` `completion.long_message_text_is_delivered` |
| GEN-011 | 2.2.5.2 | tokens | test | `c06b_done_env_messages.cpp` `completion.envchange_types_of_71_are_parsed` |
| TOK-CINF-001 | 2.2.7.3 | tokens | test | `c06_token_stream.cpp` `tokens.variable_length_tokens_the_client_does_not_use_are_skipped_by_length` |
| TOK-CINF-002 | 2.2.7.3 | tokens | test | `c06_token_stream.cpp` `tokens.variable_length_tokens_the_client_does_not_use_are_skipped_by_length`<br>`c06_token_stream.cpp` `tokens.colinfo_column_name_is_present_only_with_different_name` |
| TOK-CINF-003 | 2.2.7.3 | tokens | test | `c06_token_stream.cpp` `tokens.colinfo_column_name_is_present_only_with_different_name` |
| TOK-CMD-001 | 2.2.7.4 | tokens | test | `c06_token_stream.cpp` `tokens.colmetadata_count_is_a_ushort_column_count`<br>`c07_datatypes.cpp` `datatypes.second_result_set_replaces_the_metadata` |
| TOK-CMD-002 | 2.2.7.4 | tokens | test | `c06_token_stream.cpp` `tokens.user_type_is_a_ushort_and_does_not_change_the_type`<br>`c07_datatypes.cpp` `datatypes.user_type_is_a_ushort_and_reserved_flags_are_ignored` |
| TOK-CMD-003 | 2.2.7.4 | tokens | test | `c06_token_stream.cpp` `tokens.flags_are_a_little_endian_ushort` |
| TOK-CMD-004 | 2.2.7.4 | tokens | test | `c06_token_stream.cpp` `tokens.flags_are_a_little_endian_ushort` |
| TOK-CMD-005 | 2.2.7.4 | tokens | test | `c06_token_stream.cpp` `tokens.reserved_flag_bits_are_ignored`<br>`c07_datatypes.cpp` `datatypes.user_type_is_a_ushort_and_reserved_flags_are_ignored` |
| TOK-CMD-006 | 2.2.7.4 | tokens | test | `c06_token_stream.cpp` `tokens.table_name_is_present_only_for_text_ntext_image_columns`<br>`c07_datatypes.cpp` `datatypes.text_ntext_image_with_text_pointer` |
| TOK-CMD-007 | 2.2.7.4 | tokens | test | `c06_token_stream.cpp` `tokens.colmetadata_count_is_a_ushort_column_count`<br>`c07_datatypes.cpp` `datatypes.many_columns` |
| TOK-CMD-008 | 2.2.7.4 | tokens | test | `c06_token_stream.cpp` `tokens.colmetadata_without_columns` |
| TOK-CMD-009 | 2.2.7.4 | tokens | test | `c06_token_stream.cpp` `tokens.user_type_is_a_ushort_and_does_not_change_the_type`<br>`c07_datatypes.cpp` `datatypes.user_type_is_a_ushort_and_reserved_flags_are_ignored` |
| TOK-CMD-010 | 2.2.7.4 | tokens | test | `c06_token_stream.cpp` `tokens.column_names_are_b_varchar_in_characters`<br>`c07_datatypes.cpp` `datatypes.column_names_are_b_varchar_ucs2` |
| TOK-DCLS-001 | 2.2.7.5 | tokens | n/a: not in TDS 7.1 (introduced in TDS 7.4) |  |
| TOK-DONE-001 | 2.2.7.6 | tokens | test | `c06b_done_env_messages.cpp` `completion.done_more_means_the_response_continues`<br>`c06b_done_env_messages.cpp` `completion.an_error_in_an_earlier_statement_is_not_hidden` |
| TOK-DONE-002 | 2.2.7.6 | tokens | n/a: server-only (which statements produce a DONE; the client does not count statements) |  |
| TOK-DONE-003 | 2.2.7.6 | tokens | test | `c06b_done_env_messages.cpp` `completion.procedure_statements_complete_with_doneinproc_and_doneproc` |
| TOK-DONE-004 | 2.2.7.6 | tokens | test | `c06b_done_env_messages.cpp` `completion.done_row_count_is_4_bytes_in_71` |
| TOK-DONE-005 | 2.2.7.6 | tokens | test | `c06b_done_env_messages.cpp` `completion.done_more_means_the_response_continues`<br>`c06b_done_env_messages.cpp` `completion.response_without_final_done_is_incomplete` |
| TOK-DONE-006 | 2.2.7.6 | tokens | test | `c06b_done_env_messages.cpp` `completion.done_error_reports_the_statement_error`<br>`c06b_done_env_messages.cpp` `completion.done_error_without_an_error_token_is_still_a_failure`<br>`c06b_done_env_messages.cpp` `completion.an_error_in_an_earlier_statement_is_not_hidden` |
| TOK-DONE-007 | 2.2.7.6 | tokens | test | `c06b_done_env_messages.cpp` `completion.done_inxact_bit_is_not_an_error` |
| TOK-DONE-008 | 2.2.7.6 | tokens | test | `c06b_done_env_messages.cpp` `completion.done_count_bit_says_whether_the_row_count_is_valid` |
| TOK-DONE-009 | 2.2.7.6 | tokens | test | `c09_statemachine.cpp` `statemachine.request_timer_expiry_sends_attention_and_completes_on_its_ack` (DEV-ATTENTION) |
| TOK-DONE-010 | 2.2.7.6 | tokens | test | `c06b_done_env_messages.cpp` `completion.done_srverror_marks_the_result_set_for_discarding` |
| TOK-DONE-011 | 2.2.7.6 | tokens | test | `c06b_done_env_messages.cpp` `completion.curcmd_is_opaque` |
| TOK-DONE-012 | 2.2.7.6 | tokens | test | `c06b_done_env_messages.cpp` `completion.undefined_done_status_bits_are_ignored` |
| TOK-DIP-001 | 2.2.7.7 | tokens | test | `c06b_done_env_messages.cpp` `completion.procedure_statements_complete_with_doneinproc_and_doneproc` |
| TOK-DIP-002 | 2.2.7.7 | tokens | test | `c06b_done_env_messages.cpp` `completion.procedure_statements_complete_with_doneinproc_and_doneproc` |
| TOK-DIP-003 | 2.2.7.7 | tokens | test | `c06b_done_env_messages.cpp` `completion.doneinproc_error_fails_the_statement_and_the_procedure_continues` |
| TOK-DP-001 | 2.2.7.8 | tokens | test | `c06b_done_env_messages.cpp` `completion.procedure_statements_complete_with_doneinproc_and_doneproc`<br>`c06b_done_env_messages.cpp` `completion.doneproc_followed_by_more_only_with_done_more` |
| TOK-DP-002 | 2.2.7.8 | tokens | test | `c06b_done_env_messages.cpp` `completion.procedure_statements_complete_with_doneinproc_and_doneproc` |
| TOK-DP-003 | 2.2.7.8 | tokens | test | `c06b_done_env_messages.cpp` `completion.doneproc_followed_by_more_only_with_done_more` |
| TOK-ENV-001 | 2.2.7.9 | tokens | test | `c06b_done_env_messages.cpp` `completion.envchange_types_of_71_are_parsed` |
| TOK-ENV-002 | 2.2.7.9 | tokens | test | `c06b_done_env_messages.cpp` `completion.envchange_of_unknown_type_is_skipped_by_length` |
| TOK-ENV-003 | 2.2.7.9 | tokens | test | `c06b_done_env_messages.cpp` `completion.envchange_types_of_71_are_parsed` |
| TOK-ENV-004 | 2.2.7.9 | tokens | test | `c03_login_response.cpp` `login_response.invalid_packet_size_envchange_is_ignored`<br>`c06b_done_env_messages.cpp` `login_tokens.packet_size_envchange_applies_from_the_next_message`<br>`c06b_done_env_messages.cpp` `completion.packet_size_outside_512_to_32767_is_not_used` |
| TOK-ENV-005 | 2.2.7.9 table | tokens | test | `c06b_done_env_messages.cpp` `completion.envchange_types_of_71_are_parsed` |
| TOK-ENV-006 | 4.4 example; 2.2.7.9 type 7 | tokens | test | `c06b_done_env_messages.cpp` `completion.envchange_types_of_71_are_parsed` |
| TOK-ENV-007 | 2.2.7.9 Notes | tokens | test | `c06b_done_env_messages.cpp` `completion.envchange_types_of_71_are_parsed` |
| TOK-ENV-008 | 2.2.7.9 Notes | tokens | n/a: not in TDS 7.1 (introduced in TDS 7.2: ENVCHANGE types 8-12) |  |
| TOK-ENV-009 | 2.2.7.9 Notes | tokens | n/a: not in TDS 7.1 (introduced in TDS 7.2: ENVCHANGE types 8-17) |  |
| TOK-ENV-010 | 2.2.7.9 Notes | tokens | n/a: not in TDS 7.1 (introduced in TDS 7.2: ENVCHANGE types 18, 19; tdslite never sets RESETCONNECTION either) |  |
| TOK-ENV-011 | 2.2.7.9 table rows 13, 20 | tokens | n/a: not in TDS 7.1 (introduced in TDS 7.2: type 13; type 20 needs read-only intent, an optional feature tdslite does not implement) |  |
| TOK-ERR-001 | 2.2.7.10 | tokens | test | `c06b_done_env_messages.cpp` `completion.error_layout_has_a_ushort_line_number_in_71` |
| TOK-ERR-002 | 2.2.7.10 | tokens | test | `c06b_done_env_messages.cpp` `completion.message_with_stray_trailing_bytes_is_skipped_by_length`<br>`c06b_done_env_messages.cpp` `completion.message_shorter_than_its_fields_is_an_error_and_bounded_by_length` |
| TOK-ERR-003 | 2.2.7.10 | tokens | test | `c06b_done_env_messages.cpp` `completion.error_class_below_10_is_informational` |
| TOK-ERR-004 | 2.2.7.10 severity table | tokens | test | `c06b_done_env_messages.cpp` `completion.severity_19_stops_the_batch_but_not_the_session`<br>`c06b_done_env_messages.cpp` `completion.severity_20_and_above_is_a_failed_batch` |
| TOK-ERR-005 | 2.2.7.10 | tokens | test | `c06b_done_env_messages.cpp` `completion.error_in_a_result_set_comes_before_its_done` |
| TOK-ERR-006 | Appendix <48>, <49>, <50> | tokens | test | `c06b_done_env_messages.cpp` `completion.info_class_0_is_informational` |
| TOK-FEA-001 | 2.2.7.11 | tokens | n/a: not in TDS 7.1 (introduced in TDS 7.4: FEATUREEXTACK; a 7.1 LOGIN7 cannot carry FeatureExt) |  |
| TOK-FAI-001 | 2.2.7.12 | tokens | n/a: not in TDS 7.1 (introduced in TDS 7.4: FEDAUTHINFO) |  |
| TOK-INFO-001 | 2.2.7.13 | tokens | test | `c06b_done_env_messages.cpp` `login_tokens.info_messages_of_the_login_response`<br>`c06b_done_env_messages.cpp` `completion.error_layout_has_a_ushort_line_number_in_71`<br>`c06b_done_env_messages.cpp` `completion.long_message_text_is_delivered` |
| TOK-INFO-002 | 2.2.7.13 | tokens | test | `c06b_done_env_messages.cpp` `completion.info_fields_are_delivered`<br>`c06b_done_env_messages.cpp` `completion.info_class_0_is_informational` |
| TOK-NBC-001 | 2.2.7.15 | tokens | n/a: not in TDS 7.1 (introduced in TDS 7.3.B: NBCROW) |  |
| TOK-NBC-002 | 2.2.7.15 | tokens | n/a: not in TDS 7.1 (introduced in TDS 7.3.B: NBCROW) |  |
| TOK-OFF-001 | 2.2.7.16 | tokens | test | `c06_token_stream.cpp` `tokens.offset_token_is_a_fixed_4_byte_token` |
| TOK-OFF-002 | 2.2.7.16 | tokens | test | `c06_token_stream.cpp` `tokens.offset_token_is_a_fixed_4_byte_token` |
| TOK-ORD-001 | 2.2.7.17 | tokens | test | `c06_token_stream.cpp` `tokens.variable_length_tokens_the_client_does_not_use_are_skipped_by_length`<br>`c06_token_stream.cpp` `tokens.order_with_several_columns` |
| TOK-RST-001 | 2.2.7.18 | tokens | test | `c06_token_stream.cpp` `tokens.returnstatus_is_a_fixed_4_byte_token_in_a_batch_response`<br>`c06b_done_env_messages.cpp` `completion.procedure_statements_complete_with_doneinproc_and_doneproc` |
| TOK-RST-002 | 2.2.7.18 | tokens | test | `c06_token_stream.cpp` `tokens.returnstatus_is_a_fixed_4_byte_token_in_a_batch_response` |
| TOK-ROW-001 | 2.2.7.20 | tokens | test | `c06_token_stream.cpp` `tokens.zero_length_class_row_is_sized_by_colmetadata`<br>`c06_token_stream.cpp` `tokens.row_value_lengths_null_and_empty` |
| TOK-ROW-002 | 2.2.7.20 | tokens | test | `c06_token_stream.cpp` `tokens.row_value_lengths_null_and_empty`<br>`c07_datatypes.cpp` `datatypes.text_ntext_image_with_text_pointer`<br>`c07_datatypes.cpp` `datatypes.text_pointer_length_is_honoured` |
| TOK-SS-001 | 2.2.7.21 | tokens | n/a: not in TDS 7.1 (introduced in TDS 7.4: SESSIONSTATE) |  |
| TOK-SSPI-001 | 2.2.7.22 | tokens | test | `c06_token_stream.cpp` `tokens.sspi_token_is_skipped_by_its_ushort_length` |
| TOK-TAB-001 | 2.2.7.23 | tokens | test | `c06_token_stream.cpp` `tokens.variable_length_tokens_the_client_does_not_use_are_skipped_by_length`<br>`c06_token_stream.cpp` `tokens.tabname_is_skipped_whatever_the_table_name_form` |
| TOK-TAB-002 | 2.2.7.23 | tokens | test | `c06_token_stream.cpp` `tokens.tabname_is_skipped_whatever_the_table_name_form` |
| TOK-TVP-001 | 2.2.7.24 | tokens | n/a: not in TDS 7.1 (introduced in TDS 7.3: TVP_ROW, and it is client-to-server only) |  |
| TOK-015 | 2.2.4.2.1.3 | tokens | n/a: informative |  |
| TOK-ENV-012 | 2.2.7.9 | tokens | n/a: not in TDS 7.1 (introduced in TDS 7.2/7.4), and server-only |  |
| TOK-CMD-011 | 2.2.7.4 | tokens | n/a: not in TDS 7.1 (introduced in TDS 7.4: column encryption) |  |
<!-- /generated:matrix -->
