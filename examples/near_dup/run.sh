#!/usr/bin/env bash
# Build and run the near-duplicate screening demo against the headers in this checkout.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++17 -O2 -DNDEBUG -I"$root" "$here/near_dup.cpp" -o "$out/near_dup"
"$out/near_dup" "$@"
