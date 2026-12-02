#!/bin/sh
# Host verification for the Biquad -> AudioOutputFilterDecimate -> AudioOutput
# (I2S) retry/decimation path.
#
# Builds the REAL board filter sources in src/ against the host compatibility
# header example/Arduino.h (which only supplies missing Arduino types and
# memcpy_P -- it does not implement any filtering) and runs
# example/decimate.cpp.  That program contains a hardware-free ScriptedSink
# which refuses a configured set of output calls, one deterministic stereo
# dataset that crosses the FIR ring wrap, and compares frame-wise, chunked and
# reject-and-resend delivery against the never-blocking output for the
# decimate-only, biquad-only and Biquad->Decimate cascaded topologies.
#
# Usage: sh task_support/host_test.sh
#   CXX=clang++ sh task_support/host_test.sh
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
REPO_DIR=$(CDPATH= cd -- "$SCRIPT_DIR/.." && pwd)
scratch=$(mktemp -d "${TMPDIR:-/tmp}/host-decimate-test.XXXXXXXX")
trap 'rm -rf "$scratch"' EXIT HUP INT TERM

CXX=${CXX:-c++}

echo "== host build (-std=c++17, warnings enabled) =="
$CXX -std=c++17 -Wall -Wextra \
    -I"$REPO_DIR/example" -I"$REPO_DIR/src" \
    "$REPO_DIR/example/decimate.cpp" \
    "$REPO_DIR/src/AudioOutputFilterDecimate.cpp" \
    "$REPO_DIR/src/AudioOutputFilterBiquad.cpp" \
    -o "$scratch/decimate"
"$scratch/decimate"

echo
echo "== host build (-O2, matching release/device optimization behavior) =="
$CXX -std=c++17 -O2 -Wall -Wextra \
    -I"$REPO_DIR/example" -I"$REPO_DIR/src" \
    "$REPO_DIR/example/decimate.cpp" \
    "$REPO_DIR/src/AudioOutputFilterDecimate.cpp" \
    "$REPO_DIR/src/AudioOutputFilterBiquad.cpp" \
    -o "$scratch/decimate-o2"
"$scratch/decimate-o2"

echo
echo "task_support/host_test.sh: all host retry/decimation checks passed"
