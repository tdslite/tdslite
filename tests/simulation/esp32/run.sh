#!/usr/bin/env bash
# _________________________________________________
# Build the tdslite test firmware for ESP32 and run it in QEMU against
# a real SQL Server.
#
# Usage: run.sh
#
# Requires: platformio, gcc, Espressif's QEMU fork (qemu-system-xtensa
#           with the esp32 machine, https://github.com/espressif/qemu),
#           and an SQL Server reachable as SIM_SQL_SERVER (default
#           "mssql-2022") on port 1433.
#
# Environment:
#   SIM_SQL_SERVER  SQL Server host name/IP the firmware connects to
#   SIM_OUT_DIR     Output directory (default: <repo>/build/simulation-esp32)
#   SIM_TIMEOUT     Timeout in seconds (default: 300)
#   SIM_QEMU        QEMU executable (default: qemu-system-xtensa)
#
# SPDX-License-Identifier:    MIT
# _________________________________________________

set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../../.." && pwd)"
out="${SIM_OUT_DIR:-$root/build/simulation-esp32}"
timeout_s="${SIM_TIMEOUT:-300}"
qemu="${SIM_QEMU:-qemu-system-xtensa}"
env="esp32"

mkdir -p "$out"

echo "### Packing tdslite"
(cd "$root" && pio pkg pack -o "$out/tdslite.tar.gz" >/dev/null)

echo "### Building qemu_netbridge"
gcc -O2 -Wall -Wextra -o "$out/qemu_netbridge" "$here/qemu_netbridge.c"

export TDSLITE_PKG="$out/tdslite.tar.gz"
export PLATFORMIO_WORKSPACE_DIR="$out/pio"
if [ -n "${SIM_SQL_SERVER:-}" ]; then
    export PLATFORMIO_BUILD_FLAGS="${PLATFORMIO_BUILD_FLAGS:-} -DSIM_SQL_SERVER=\\\"${SIM_SQL_SERVER}\\\""
fi
# The package always has the same version, so make sure PlatformIO
# doesn't keep using a previously installed copy.
rm -rf "$out/pio/libdeps"

echo "### [$env] Building firmware"
pio run -s -d "$here" -e "$env"

echo "### [$env] Creating flash image"
build="$out/pio/build/$env"
# A 4 MB flash image, filled with 0xff, with the bootloader, the partition
# table and the firmware at their usual offsets (multiples of 4096).
dd if=/dev/zero bs=1M count=4 2>/dev/null | tr '\000' '\377' >"$build/flash.bin"
dd if="$build/bootloader.bin" of="$build/flash.bin" bs=4096 seek=$((0x1000 / 4096)) conv=notrunc 2>/dev/null
dd if="$build/partitions.bin" of="$build/flash.bin" bs=4096 seek=$((0x8000 / 4096)) conv=notrunc 2>/dev/null
dd if="$build/firmware.bin" of="$build/flash.bin" bs=4096 seek=$((0x10000 / 4096)) conv=notrunc 2>/dev/null

echo "### [$env] Running in QEMU"
if "$out/qemu_netbridge" "$timeout_s" "$qemu" -nographic -monitor none -machine esp32 \
    -drive "file=$build/flash.bin,if=mtd,format=raw" \
    -global driver=timer.esp32.timg,property=wdt_disable,value=true; then
    echo "### [$env] PASSED"
else
    echo "### [$env] FAILED (exit code $?)"
    exit 1
fi
