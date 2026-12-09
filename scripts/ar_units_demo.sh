#!/usr/bin/env bash
# Build the library and run the AR unit-conversion / long-series demo.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
build="$(mktemp -d)"
trap 'rm -rf "$build"' EXIT
if ! { cmake -S "$root" -B "$build" && cmake --build "$build" --target arunits -j 4; } >"$build/build.log" 2>&1; then
  tail -n 30 "$build/build.log"
  exit 1
fi
exe="$(find "$build" -type f -name arunits -perm -u+x | head -n 1)"
"$exe" "$root/data" | grep -v -e '^$' -e '^AIC Estimate'
