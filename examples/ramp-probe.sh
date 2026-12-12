#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cd "$root"
"${CXX:-c++}" -std=c++17 -O3 -Iinclude src/*.cpp examples/ramp_probe.cpp -o "$work/ramp"
"$work/ramp"
