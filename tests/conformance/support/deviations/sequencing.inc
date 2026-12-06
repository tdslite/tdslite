// Deviation registry entries ({id, section, level, summary}), one area per
// file so areas can be edited independently. Included into k_deviations[].
// Area: sequencing
{"DEV-LOGIN-NO-DONE", "2.2.2.2, 3.2.5.4", "MUST",
 "Login is reported successful as soon as a LOGINACK is seen, even if the login response "
 "ends (EOM) without a final DONE, or its last DONE has DONE_MORE set. Such a response is "
 "not structurally valid, so the login MUST fail. (A connection lost after the LOGINACK is "
 "handled correctly.)"},
