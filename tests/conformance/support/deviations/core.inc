// Deviation registry entries ({id, section, level, summary}), one area per
// file so areas can be edited independently. Included into k_deviations[].
{"DEV-PRELOGIN", "3.2.4, 3.3.5.1", "MUST",
 "No PRELOGIN is sent: the client opens with LOGIN7. SQL Server accepts this from "
 "7.x clients, but the spec requires PRELOGIN first."},
{"DEV-PACKETID", "2.2.3.2, 2.2.3.1.5", "MUST",
 "PacketID is always 0: it is not incremented across the packets of a "
 "multi-packet message. (Servers currently ignore PacketID.)"},
{"DEV-ATTENTION", "3.2.4, 3.2.5.8, 3.2.6", "MUST (if a request timer exists)",
 "No Attention (cancel) support. When the receive timeout expires, the connection is "
 "closed instead of sending an Attention message and waiting for DONE_ATTN."},
{"DEV-UNEXPECTED-TYPE", "2.2.3.1.1", "SHOULD",
 "A server packet of an unexpected type (anything but 0x04) does not disconnect: its "
 "data is ignored."},
{"DEV-LOGIN-FAIL-CLOSE", "3.2.5.4", "MUST",
 "After a failed login, the connection is left open instead of being closed."},
{"DEV-INVALID-CLOSE", "3.2.5, 3.2.5.8", "MUST",
 "A structurally invalid response (e.g. an unknown data type) is discarded and reported, "
 "but the connection stays open instead of being closed."},
{"DEV-UPPER-EVENTS", "3.2.4", "MUST",
 "Bulk Load and Transaction Manager Request client requests are not offered."},
{"DEV-RETURNVALUE", "2.2.7.19", "MUST",
 "RETURNVALUE (0xAC) is treated as a USHORT-length token. In TDS 7.x it has no length "
 "field: its size follows from its TYPE_INFO, so the token stream loses sync."},
{"DEV-ALTMETADATA", "2.2.7.1, 2.2.7.2", "MUST",
 "ALTMETADATA/ALTROW (COMPUTE results) are not parsed: the rest of the response is "
 "discarded and reported as a response error."},
{"DEV-SSVARIANT", "2.2.5.5.4", "MUST",
 "sql_variant (0x62) columns are not supported: the response is reported as an error."},
{"DEV-DECIMAL-WIDTH", "2.2.5.5.1.6", "MUST",
 "sql_decimal requires the magnitude to have the precision's maximum width; the spec "
 "allows a narrower one (any of 4/8/12/16 bytes). Such values are reported invalid."},
{"DEV-LEGACY-TYPES", "2.2.5.4.3", "MUST",
 "Legacy BYTELEN types CHAR/VARCHAR/BINARY/VARBINARY (0x2F/0x27/0x2D/0x25) and "
 "DECIMAL/NUMERIC (0x37/0x3F) are not parsed."},
