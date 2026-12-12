#!/bin/sh
set -eu
TMP_OUT=$(mktemp -d)
trap 'rm -rf "$TMP_OUT"' EXIT
cd "$(dirname "$0")/.."
c++ -O2 -std=c++17 -Iinclude examples/closing_calendar.cpp -o "$TMP_OUT/closing"
TZ=UTC0 "$TMP_OUT/closing"
