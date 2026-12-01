# _______________________________________________________
# tdslite mock network impl. CMakeLists file
#
# @file   CMakeLists.txt
# @author mkg <me@mustafagilor.com>
# @date   20.04.2022
#
# SPDX-License-Identifier:    MIT
# _______________________________________________________

# TLS (TDS 8.0 strict mode): tdslite.net.asio.tls, through boost::asio::ssl.
# Only when OpenSSL is available; the plain tdslite.net.asio doesn't use it.
# With conan, OpenSSL comes from the conanfile (see .conan/conanfile.py).
find_package(OpenSSL QUIET)
set(TDSLITE_ASIO_TLS_TARGET "")
if(OpenSSL_FOUND)
    message(STATUS "tdslite.net.asio.tls: enabled (OpenSSL ${OpenSSL_VERSION}${OPENSSL_VERSION})")
    set(TDSLITE_ASIO_TLS_TARGET
        TARGET TYPE SHARED
               SUFFIX .asio.tls
               LINK PRIVATE tdslite
                            Boost::Boost
                            OpenSSL::SSL
                            OpenSSL::Crypto
               SOURCES ${CMAKE_CURRENT_LIST_DIR}/src/tdsl_netimpl_asio_tls
               # Every target gets all of src/ otherwise
               EXCLUDE_SOURCES "/tdsl_netimpl_asio$"
    )
else()
    message(STATUS "tdslite.net.asio.tls: disabled (OpenSSL not found)")
endif()

make_component(
    tdslite.net
    TARGET TYPE SHARED
           SUFFIX .asio
           LINK PRIVATE tdslite
                        Boost::Boost
           SOURCES ${CMAKE_CURRENT_LIST_DIR}/src/tdsl_netimpl_asio
           # No TLS (and no OpenSSL) in the plain implementation
           EXCLUDE_SOURCES "/tdsl_netimpl_asio_tls$"
    ${TDSLITE_ASIO_TLS_TARGET}
)

# A static OpenSSL (conan) is linked into the shared library: keep its
# symbols out of the library's exports, so they can't clash with another
# OpenSSL in the same program.
if(TARGET tdslite.net.asio.tls AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(tdslite.net.asio.tls PRIVATE "LINKER:--exclude-libs,ALL")
endif()

# (mkg): I know this looks stupid but Arduino Library Index picks EVERYTHING
# listed under the repository, regardless of what's been excluded in
# .gitattributes file, and there's no option to exclude any folder either.
# We were shipping the src/tdsl_netimpl_asio file as src/tdsl_netimpl_asio.cxx
# before, because the Arduino IDE was not picking the "cxx" extension as a source
# file extension, but that seems to be changed with the version (2.3.2).
# Sketch compilations fail with mission "asio" header error, which should not be
# a part of the compilation in the first place.
#
# Now, we're trying to avoid this by simply removing the extension from the file
# altogether. The "hack" below allows CMake to recognize this file as a C++ file.
# Upstream issue: https://github.com/arduino/libraries-repository-engine/issues/59
set_source_files_properties(src/tdsl_netimpl_asio src/tdsl_netimpl_asio_tls PROPERTIES LANGUAGE CXX)
