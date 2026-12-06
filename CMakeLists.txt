# _________________________________________________________
# tds-lite project top level CMakeLists.txt file
#
# @file   CMakeLists.txt
# @author mkg <me@mustafagilor.com>
# @date   12.04.2022
#
# SPDX-License-Identifier:    MIT
# _________________________________________________________

# When tdslite is used as an ESP-IDF component, the ESP-IDF build system
# processes this file (once in script mode to collect requirements, then
# normally). tdslite is header-only, so registering the include directory
# is all that's needed. The rest of this file is the development build
# (tests, examples), which must not run in that case.
if(ESP_PLATFORM)
    # esp-tls: for the TLS implementation (tdslite-net/esp-idf/), only
    # compiled when an application includes it
    idf_component_register(INCLUDE_DIRS "src" REQUIRES lwip esp-tls)
    return()
endif()

cmake_minimum_required(VERSION 3.23)

# Enabled languages for the project
enable_language(C CXX)

# Include miscallenaous functions defined by us, such as 
# `read_environment_file(...)` and `maybe_run_conan()`.
include(.cmake/project-functions.cmake)

# `project-metadata.env` file contains properties such as project name, version 
# description. These variables are shared between several entities  so they're 
# aggregated into single file for convenience. 
read_environment_file("project-metadata.env")

# Define the top-level project. This defines the version for subsequen project(...) calls and
# also the stuff like CPack package name, version etc. 
project(
    ${PROJECT_METADATA_NAME}
    VERSION ${PROJECT_METADATA_VERSION_MAJOR}.${PROJECT_METADATA_VERSION_MINOR}.${PROJECT_METADATA_VERSION_REVISION}
    LANGUAGES CXX
    DESCRIPTION ${PROJECT_METADATA_DESCRIPTION}
)

set(CONAN_SYSTEM_INCLUDES "On")

# Include hadouken
include(.hadouken/hadouken.cmake)

# Print VCS status to stdout
hdk_git_print_status()

# Project external dependencies
include(.cmake/project-dependencies.cmake)

# Project-specific configurations
include(.cmake/project-configuration.cmake)

# Components of the project
add_subdirectory(src)
add_subdirectory(src/tdslite-net/asio)
add_subdirectory(tests/unit)
add_subdirectory(tests/integration)
add_subdirectory(tests/conformance)
add_subdirectory(tests/cxxcompat)
add_subdirectory(examples/minimal-sql-shell)

# Remove .gcda files. clang is having trouble merging
# multiple .gcda files from different compilations and
# causes executables to emit a long "corrupt arc tag"
# message to console.
add_custom_target(
    remove_gcda_files ALL
    COMMAND find "${PROJECT_BINARY_DIR}" -name "*.gcda" -exec rm {} "\;"
    COMMENT "Removing .gcda files..."
)