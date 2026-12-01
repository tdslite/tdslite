# _______________________________________________________
# tdslite integration tests
#
# @file   CMakeLists.txt
# @author mkg <me@mustafagilor.com>
# @date   12.04.2022
#
# SPDX-License-Identifier:    MIT
# _______________________________________________________

# TLS (TDS 8.0 strict mode), when tdslite.net.asio.tls is built (OpenSSL
# found). Skipped at run time unless TDSL_TLS_TEST_CA_FILE is set, see the
# file's header and tests/integration/tls/.
set(TDSLITE_IT_TLS_TARGET "")
if(TARGET tdslite.net.asio.tls)
    set(TDSLITE_IT_TLS_TARGET
        TARGET  TYPE UNIT_TEST
                SUFFIX .tdsl_asio_tls
                SOURCES it_tdsl_asio_tls.cpp
                LINK PRIVATE tdslite.net.asio.tls
    )
endif()

make_component(
    tdslite.tests.it
    TARGET  TYPE UNIT_TEST
            SUFFIX .tdsl_login_context
            SOURCES it_tdsl_login_context.cpp

    TARGET  TYPE UNIT_TEST
            SUFFIX .tdsl_command_context
            SOURCES it_tdsl_command_context.cpp

    TARGET  TYPE UNIT_TEST
            SUFFIX .tdsl_driver
            SOURCES it_tdsl_driver.cpp
            LINK PRIVATE tdslite.net.asio

    TARGET  TYPE UNIT_TEST
            SUFFIX .tdsl_socket_driver
            SOURCES it_tdsl_socket_driver.cpp

    ${TDSLITE_IT_TLS_TARGET}

    ALL_NO_AUTO_COMPILATION_UNIT
    ALL_WITH_COVERAGE
    ALL_COVERAGE_TARGETS tdslite
    ALL_COVERAGE_REPORT_OUTPUT_DIRECTORY "${TDSLITE_PROJECT_BUILD_DIRECTORY}/cc_reports" 
    ALL_LINK PRIVATE tdslite tdslite.net.asio
)


