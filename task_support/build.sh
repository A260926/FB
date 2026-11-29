#!/bin/bash
set -eo pipefail
mkdir -p .task-build
cxx=${CXX:-c++}
extra=()
while IFS= read -r f; do extra+=("$f"); done < <(find src -name '*.cpp' -type f | sort)
"$cxx" -std=c++17 -O2 -Isrc test/native/test_encode_iframe.cpp "${extra[@]}" -o .task-build/encode_iframe
"$cxx" -std=c++17 -O2 -Isrc test/native/test_decode_bframe.cpp "${extra[@]}" -o .task-build/decode_bframe
