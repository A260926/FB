#!/bin/bash
# Build and run the export/reload benchmark against the AudioFile.h in the repo root.
# Usage: tools/session_bench/run.sh [channels] [seconds] [bitDepth] [wav|aiff]
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
c++ -std=c++17 -O2 -I"$ROOT" "$ROOT/tools/session_bench/session_bench.cpp" -o "$OUT/session_bench"
"$OUT/session_bench" "${1:-8}" "${2:-60}" "${3:-24}" "${4:-wav}" "$OUT"
