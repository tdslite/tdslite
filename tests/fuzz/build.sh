#!/usr/bin/env bash
# _________________________________________________
# Build the fuzz targets with libFuzzer, AddressSanitizer
# and UndefinedBehaviorSanitizer.
#
# Usage: tests/fuzz/build.sh [output dir]   (default: build-fuzz)
#
# Environment:
#   CXX       A clang++ with libFuzzer (default: clang++)
#   CXXFLAGS  Extra flags. Under ClusterFuzzLite/OSS-Fuzz these
#             hold the sanitizer flags, and LIB_FUZZING_ENGINE
#             the fuzzer's runtime.
#
# SPDX-License-Identifier:    MIT
# _________________________________________________

set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
root="$here/../.."
out="${1:-${OUT:-build-fuzz}}"
mkdir -p "$out"
# Absolute: the seed corpora are zipped from inside their directories
out="$(cd "$out" && pwd)"

cxx="${CXX:-clang++}"
if [ -n "${LIB_FUZZING_ENGINE:-}" ]; then
    # ClusterFuzzLite / OSS-Fuzz: they choose the sanitizers and the engine
    flags="${CXXFLAGS:-}"
    engine="$LIB_FUZZING_ENGINE"
else
    flags="-g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=undefined ${CXXFLAGS:-}"
    engine="-fsanitize=fuzzer"
fi

for target in fuzz_login fuzz_query fuzz_request; do
    echo "### $target"
    # shellcheck disable=SC2086 # CXX and the flags are lists of words
    $cxx -std=c++11 $flags -I "$root/src" "$here/$target.cpp" $engine -o "$out/$target"
done

# Seed inputs and the dictionary, named the way libFuzzer and
# ClusterFuzzLite pick them up next to each target
for target in fuzz_login fuzz_query fuzz_request; do
    cp "$here/tds.dict" "$out/$target.dict"
    if [ -d "$here/corpus/$target" ]; then
        (cd "$here/corpus/$target" && zip -q -r "$out/${target}_seed_corpus.zip" . 2>/dev/null) ||
            true
    fi
done
