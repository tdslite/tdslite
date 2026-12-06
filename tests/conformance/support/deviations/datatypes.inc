// Deviation registry entries ({id, section, level, summary}), one area per
// file so areas can be edited independently. Included into k_deviations[].
// Area: datatypes
{"DEV-NULLTYPE-VALUE", "2.2.5.4.1", "MUST",
 "tdslite defines NULLTYPE as 0x01 instead of 0x1F: a 0x1F column is rejected as an unknown "
 "type, and the undefined type code 0x01 is accepted as a zero-length column. (No wire impact "
 "with SQL Server, which never sends NULLTYPE.)"},
{"DEV-DECIMAL-PRECISION", "2.2.5.5.1.6", "MUST",
 "sql_decimal decodes only precision 1-18: decimal/numeric values of precision 19-38 (8-, 12- "
 "and 16-byte magnitudes) are reported invalid. The raw field bytes are delivered correctly."},
{"DEV-TEXT-LENGTH", "2.2.5.4.3", "MUST",
 "TEXT/NTEXT/IMAGE value lengths are not range-checked: a length above 0x7FFFFFFF (other than "
 "the 0xFFFFFFFF NULL) is taken at face value, so the client waits for the data and reports a "
 "lost connection instead of rejecting the response as malformed (\"No other length "
 "specification is supported\")."},
