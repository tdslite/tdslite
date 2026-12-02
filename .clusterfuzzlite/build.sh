#!/bin/bash -eu
# ClusterFuzzLite build: CXX, CXXFLAGS, LIB_FUZZING_ENGINE and OUT
# come from the base image and select the sanitizer and engine.
bash "$SRC/tdslite/tests/fuzz/build.sh" "$OUT"
