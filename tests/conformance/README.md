# TDS 7.1 conformance harness

Checks tdslite against [MS-TDS] (revision 33.0, `extras/docs/ms-tds-r33.0.pdf`) as a **TDS 7.1 Revision 1
client**, in both directions:

- **What the client sends**: packet headers, LOGIN7, SQLBatch, RPC, byte for byte.
- **How the client handles what the server sends**: token streams, data types, packet reassembly, the
  session state machine.

The real `tdsl_driver` runs against an in-memory scripted server. There is no network and no SQL Server.
Every test is traceable to a spec section. `REQUIREMENTS.md` has the matrix, the known deviations and the
spec ambiguities.

## Layout

| File | Contents |
|---|---|
| `support/wire.hpp` | Byte writer/reader (little/big endian, UCS-2, B_VARCHAR, US_VARCHAR, ...) |
| `support/tds71_spec.hpp` | Spec constants with section references. Deliberately independent of tdslite's own headers, so a wrong library constant cannot make a test pass |
| `support/fake_server.hpp` | `fake_server`: records client packets, checks every header (type, Length, status bits, PacketID, Window), releases scripted responses only after EOM. `loopback_net`: the `network_io_base` implementation that connects the driver to it |
| `support/server_tokens.hpp` | Builders for server tokens in the 7.1 layout (DONE with 4-byte row count, USHORT LineNumber, ...), COLMETADATA/ROW for every type, `packetize()` |
| `support/client_messages.hpp` | Independent decoders for LOGIN7 (86-byte 7.1 fixed part), SQLBatch, RPC |
| `support/deviations.hpp` | Registry of known deviations and the `TDS_DEVIATION` macro |
| `support/conformance.hpp` | `conformance_test` fixture, the `TDS_SPEC` macro |
| `support/deviations/<area>.inc` | Deviation registry entries, one file per area |
| `requirements/<area>.md` | The requirement catalog: every normative statement of MS-TDS in scope, with quote, section and disposition |
| `tools/coverage.py` | Checks that every requirement is tested or has a recorded reason; generates the tables in REQUIREMENTS.md |
| `c00_harness_selftest.cpp` | Decoders and builders checked against the MS-TDS section 4 examples |
| `c01_packets.cpp` | Packet header, splitting, packet size negotiation, reassembly (2.2.3) |
| `c02_login7.cpp` | LOGIN7 content (2.2.6.4) |
| `c02b_prelogin.cpp` | PRELOGIN as the spec requires it (2.2.6.5). Skipped under DEV-PRELOGIN until tdslite sends one |
| `c03_login_response.cpp` | LOGINACK, failed logins, login sequencing (2.2.7.14, 3.2.5) |
| `c04_sqlbatch.cpp` | SQLBatch (2.2.6.7) |
| `c05_rpc.cpp` | RPC: sp_executesql, parameter encoding (2.2.6.6) |
| `c05b_rpc_param_types.cpp` | Every RPC parameter type tdslite accepts: TYPE_INFO, value, NULL, declaration (2.2.6.6, 2.2.5) |
| `c06_token_stream.cpp` | Token classes, DONE*, ENVCHANGE, ERROR/INFO, tokens split anywhere (2.2.4, 2.2.7) |
| `c06b_done_env_messages.cpp` | DONE/DONEPROC/DONEINPROC, ENVCHANGE, ERROR/INFO (2.2.7.6-10, 2.2.7.13) |
| `c07_datatypes.cpp` | Every TDS 7.1 data type in COLMETADATA + ROW, NULLs, value interpretation (2.2.5) |
| `c07b_datatypes_emit.cpp` | Data type encodings on the client side, through RPC parameters (2.2.5) |
| `c08_sequencing.cpp` | RPC responses, RETURNVALUE, COMPUTE, client state machine (2.2.2, 3.2) |
| `c09_statemachine.cpp` | Client state machine and timers (section 3) |

## Running

It is part of the normal build (`tests/conformance/CMakeLists.txt`, target suffix `.tds71`):

```sh
cmake --build build --target tdslite.tests.conformance.tds71
./build/tests/conformance/tdslite.tests.conformance.tds71
```

Strict mode turns known deviations into failures. Use it to see the full list of what tdslite gets wrong,
or to check that a fix took effect:

```sh
TDS71_STRICT=1 ./build/tests/conformance/tdslite.tests.conformance.tds71
```

To get a traceability report (each test's `spec_section`, `requirement` and, where applicable,
`deviation` property):

```sh
./build/tests/conformance/tdslite.tests.conformance.tds71 --gtest_output=xml:tds71.xml
```

## Requirement coverage

```sh
python tests/conformance/tools/coverage.py               # fails if any requirement is uncovered
python tests/conformance/tools/coverage.py --area tokens # one area, with its problems listed
python tests/conformance/tools/coverage.py --update-doc  # regenerate the tables in REQUIREMENTS.md
```

A requirement is covered when a test cites its ID in `TDS_SPEC`, or when its entry records why it does
not bind tdslite (`n/a: ...`) or cannot be observed (`untestable: ...`).

## How results are reported

- **Fail**: tdslite breaks a spec rule that has no registered deviation. This is a regression or a new
  finding.
- **Skipped with "known deviation DEV-..."**: tdslite breaks a registered rule. The skip message gives the
  section and the reason.
- **Wire violations**: the fake server checks every packet the client sends, in every test. A violation
  fails the test in `TearDown`, unless it is tagged with a known deviation (it is then recorded as the
  `wire_deviations` property). In strict mode it fails, which is why every multi-packet test fails under
  `TDS71_STRICT=1` while DEV-PACKETID is open.
- **Advisories**: things that are not required for 7.1 but are worth knowing, such as a short non-final
  packet (a MUST only from 7.3). They are recorded as the `advisories` property and never fail a test.

## Adding a test

```cpp
TEST_F(tokens, something_the_spec_requires) {
    TDS_SPEC("2.2.7.6", "TOK-DONE-...");      // section, and a short requirement name
    auto r = query("SELECT 1", concat({done(k_done_count, 1)}));
    EXPECT_TRUE(r);
}
```

- Build server responses with `server_tokens.hpp`. Use the 7.1 layout; if you need a raw token, write it
  with `writer`.
- Check client bytes with the decoders in `client_messages.hpp`, never with tdslite's own encoders.
- Take constants from `tds71_spec.hpp`, and add a section reference for any new one.
- If tdslite breaks the rule on purpose, or the fix is not planned yet, add an entry to
  `support/deviations/<area>.inc` and put `TDS_DEVIATION("DEV-...")` at the top of the test.
- Cite catalog IDs from `requirements/<area>.md`. For a statement the catalog lacks, add an entry
  (quote, section, disposition) first.
- Run `tools/coverage.py`, then `tools/coverage.py --update-doc`.
