#!/usr/bin/env bash
# _________________________________________________
# Build the tdslite AVR test firmware and run it in simavr against a
# real SQL Server.
#
# Usage: run.sh [env...]          (default: mega2560 uno)
#
# Requires: platformio, gcc, simavr headers/library (libsimavr-dev),
#           libelf-dev, and an SQL Server reachable as SIM_SQL_SERVER
#           (default "mssql-2022") on port 1433.
#
# Environment:
#   SIM_SQL_SERVER  SQL Server host name/IP the firmware connects to
#   SIM_OUT_DIR     Output directory (default: <repo>/build/simulation-avr)
#   SIM_TIMEOUT     Per-board timeout in seconds (default: 300)
#
# SPDX-License-Identifier:    MIT
# _________________________________________________

set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../../.." && pwd)"
out="${SIM_OUT_DIR:-$root/build/simulation-avr}"
timeout_s="${SIM_TIMEOUT:-300}"

declare -A mcu_of=([mega2560]=atmega2560 [uno]=atmega328p)

if [ $# -gt 0 ]; then envs=("$@"); else envs=(mega2560 uno); fi

mkdir -p "$out"

echo "### Packing tdslite"
(cd "$root" && pio pkg pack -o "$out/tdslite.tar.gz" >/dev/null)

echo "### Building simavr_netbridge"
gcc -O2 -Wall -Wextra -o "$out/simavr_netbridge" "$here/simavr_netbridge.c" -lsimavr -lelf

export TDSLITE_PKG="$out/tdslite.tar.gz"
export TDSLITE_ROOT="$root"
export PLATFORMIO_WORKSPACE_DIR="$out/pio"
if [ -n "${SIM_SQL_SERVER:-}" ]; then
    export PLATFORMIO_BUILD_FLAGS="${PLATFORMIO_BUILD_FLAGS:-} -DSIM_SQL_SERVER=\\\"${SIM_SQL_SERVER}\\\""
fi
# The package always has the same version, so make sure PlatformIO
# doesn't keep using a previously installed copy.
rm -rf "$out/pio/libdeps"

failed=()
for env in "${envs[@]}"; do
    mcu="${mcu_of[$env]:-}"
    if [ -z "$mcu" ]; then
        echo "unknown env: $env" >&2
        exit 2
    fi
    echo "### [$env] Building firmware"
    pio run -s -d "$here/sketch" -e "$env"
    echo "### [$env] Running in simavr ($mcu)"
    if "$out/simavr_netbridge" "$out/pio/build/$env/firmware.elf" "$mcu" 16000000 "$timeout_s"; then
        echo "### [$env] PASSED"
    else
        echo "### [$env] FAILED (exit code $?)"
        failed+=("$env")
    fi
done

if [ ${#failed[@]} -gt 0 ]; then
    echo "### Failed: ${failed[*]}"
    exit 1
fi
echo "### All passed: ${envs[*]}"
