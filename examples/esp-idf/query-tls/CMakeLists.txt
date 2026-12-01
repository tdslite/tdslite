# _________________________________________________________
# tdslite ESP-IDF example: connect to SQL Server over TLS
# (TDS 8.0 strict mode) and run queries
#
# SPDX-License-Identifier:    MIT
# _________________________________________________________

cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(tdslite-query-tls)
