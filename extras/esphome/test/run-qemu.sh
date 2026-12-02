#!/usr/bin/env bash
# _________________________________________________
# Run an ESPHome firmware (test/qemu-tls.yaml) in Espressif's QEMU, with the
# emulated OpenCores Ethernet MAC and QEMU's user-mode network, and check
# its log: "@@DONE", 4 "OK:" lines and no "FAIL:".
#
# Usage: run-qemu.sh <ESPHome build dir, e.g. test/.esphome/build/tlstest>
# Requires: Espressif's QEMU fork (qemu-system-xtensa with the esp32
#           machine), and SQL Server on port 1433 of this host.
# Environment:
#   SIM_TIMEOUT     Timeout in seconds (default: 180)
#   SIM_QEMU        QEMU executable (default: qemu-system-xtensa)
#   SIM_EXPECT_OK   How many "OK:" lines to expect (default: 4)
#
# SPDX-License-Identifier:    MIT
# _________________________________________________

set -euo pipefail

build="${1:?usage: $0 <ESPHome build dir>}"
timeout_s="${SIM_TIMEOUT:-180}"
qemu="${SIM_QEMU:-qemu-system-xtensa}"
expect_ok="${SIM_EXPECT_OK:-4}"

image="$(find "$build" -name firmware.factory.bin | head -n 1)"
if [ -z "$image" ]; then
    echo "### No firmware.factory.bin under $build: compile the firmware first"
    exit 2
fi

# QEMU wants the whole 4 MB flash; the factory image is shorter
flash="$(mktemp)"
log="$(mktemp)"
qemu_out="$(mktemp)"
cp "$image" "$flash"
truncate -s 4M "$flash"
: >"$log"

echo "### Running $image in QEMU (timeout ${timeout_s}s)"
"$qemu" -display none -monitor none -machine esp32 \
    -drive "file=$flash,if=mtd,format=raw" \
    -nic user,model=open_eth \
    -global driver=timer.esp32.timg,property=wdt_disable,value=true \
    -serial "file:$log" \
    </dev/null >"$qemu_out" 2>&1 &
qemu_pid=$!
trap 'kill "$qemu_pid" 2>/dev/null || true; rm -f "$flash" "$log" "$qemu_out"' EXIT

result=timeout
for _ in $(seq 1 "$timeout_s"); do
    if grep -q '@@DONE' "$log"; then
        result=done
        break
    fi
    if grep -q '^Guru Meditation Error' "$log"; then
        sleep 2 # let the backtrace reach the log
        result=panic
        break
    fi
    if ! kill -0 "$qemu_pid" 2>/dev/null; then
        result=exited
        break
    fi
    sleep 1
done

# The firmware's log, without ESPHome's colour codes
sed 's/\x1b\[[0-9;]*m//g' "$log"
echo "### QEMU messages:"
cat "$qemu_out"

if [ "$result" != done ]; then
    echo "### FAILED ($result)"
    exit 1
fi
ok="$(grep -c 'OK: ' "$log" || true)"
if grep -q 'FAIL: ' "$log" || [ "$ok" -ne "$expect_ok" ]; then
    echo "### FAILED ($ok of $expect_ok checks OK)"
    exit 1
fi
echo "### PASSED ($ok checks OK)"
