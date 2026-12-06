# _______________________________________________________
# tdslite TDS 7.1 conformance tests
#
# One executable: the real driver against a scripted
# in-memory server, checked against MS-TDS (see
# README.md and REQUIREMENTS.md in this directory).
#
# @file   CMakeLists.txt
#
# SPDX-License-Identifier:    MIT
# _______________________________________________________

make_component(
    tdslite.tests.conformance
    TARGET  TYPE UNIT_TEST
            SUFFIX .tds71
            SOURCES c00_harness_selftest.cpp
                    c01_packets.cpp
                    c02_login7.cpp
                    c02b_prelogin.cpp
                    c03_login_response.cpp
                    c04_sqlbatch.cpp
                    c05_rpc.cpp
                    c05b_rpc_param_types.cpp
                    c06_token_stream.cpp
                    c06b_done_env_messages.cpp
                    c07_datatypes.cpp
                    c07b_datatypes_emit.cpp
                    c08_sequencing.cpp
                    c09_statemachine.cpp
            LINK tdslite

    ALL_NO_AUTO_COMPILATION_UNIT
    ALL_WITH_COVERAGE
)
