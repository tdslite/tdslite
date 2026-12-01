#!/usr/bin/env bash
# _________________________________________________
# Run the tdslite ESP-IDF test firmware in QEMU against a real SQL Server,
# over the emulated OpenCores Ethernet MAC and QEMU's user-mode network.
#
# Usage: run.sh [build-dir]
#
# The firmware must be built first, e.g.:
#   idf.py -C tests/simulation/esp-idf build
#   (cd tests/simulation/esp-idf/build && \
#    python -m esptool --chip esp32 merge_bin --fill-flash-size 4MB -o flash.bin @flash_args)
#
# Requires: Espressif's QEMU fork (qemu-system-xtensa with the esp32 machine,
#           https://github.com/espressif/qemu), and an SQL Server listening on
#           port 1433 of this host (the firmware connects to 10.0.2.2, which is
#           the host as seen from QEMU's user-mode network).
#
# Environment:
#   SIM_TIMEOUT     Timeout in seconds (default: 300)
#   SIM_QEMU        QEMU executable (default: qemu-system-xtensa)
#   SIM_LOG         Where to write the QEMU output (default: a temporary file)
#
# SPDX-License-Identifier:    MIT
# _________________________________________________

set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
build="${1:-$here/build}"
timeout_s="${SIM_TIMEOUT:-300}"
qemu="${SIM_QEMU:-qemu-system-xtensa}"
flash="$build/flash.bin"
# Not in the build directory, which may belong to root (Docker builds)
if [ -n "${SIM_LOG:-}" ]; then
    log="$SIM_LOG"
    remove_log=""
else
    log="$(mktemp)"
    remove_log="$log"
fi

if [ ! -f "$flash" ]; then
    echo "### $flash not found, build the firmware first (see the comment at the top of $0)"
    exit 2
fi

# QEMU needs write access to the flash image (the firmware writes to flash,
# e.g. nvs_flash_init()), but the build directory may belong to root. Run on
# a copy, which also leaves the build output untouched.
flash_copy="$(mktemp)"
cp "$flash" "$flash_copy"

# QEMU writes the firmware's serial output (UART0) straight into the log
# file. QEMU's own messages go to a separate file.
qemu_out="$(mktemp)"
: >"$log"

echo "### Running in QEMU (timeout ${timeout_s}s)"
"$qemu" -display none -monitor none -machine esp32 \
    -drive "file=$flash_copy,if=mtd,format=raw" \
    -nic user,model=open_eth \
    -global driver=timer.esp32.timg,property=wdt_disable,value=true \
    -serial "file:$log" \
    </dev/null >"$qemu_out" 2>&1 &
qemu_pid=$!

# Show the firmware's output while it runs
tail -n +1 -f "$log" &
tail_pid=$!

trap 'kill "$qemu_pid" "$tail_pid" 2>/dev/null || true; rm -f "$flash_copy" "$qemu_out" $remove_log' EXIT

result=""
for _ in $(seq 1 "$timeout_s"); do
    if grep -q '^@@PASS' "$log"; then
        result=pass
        break
    fi
    if grep -q '^@@FAIL' "$log"; then
        result=fail
        break
    fi
    # A panic reboots the chip, which would just repeat until the timeout
    if grep -q '^Guru Meditation Error' "$log"; then
        # Let the register dump and the backtrace reach the log
        sleep 2
        result=panic
        break
    fi
    if ! kill -0 "$qemu_pid" 2>/dev/null; then
        result=exited
        break
    fi
    sleep 1
done

# Give tail a moment to print the last lines
sleep 1
kill "$tail_pid" 2>/dev/null || true
echo
echo "### QEMU messages:"
cat "$qemu_out"

case "$result" in
    pass)
        echo "### PASSED"
        ;;
    fail)
        echo "### FAILED"
        exit 1
        ;;
    exited)
        echo "### FAILED (QEMU exited)"
        exit 4
        ;;
    panic)
        echo "### FAILED (firmware panic; decode the backtrace with the .elf, e.g."
        echo "###   xtensa-esp32-elf-addr2line -pfiaC -e build/tdslite-sim-idf.elf <addresses>)"
        exit 6
        ;;
    *)
        echo "### FAILED (timeout)"
        exit 5
        ;;
esac
