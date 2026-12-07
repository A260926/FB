#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$1; shift
objects=()
while IFS= read -r object; do objects+=("$object"); done < <(find build -type f -name '*.o' ! -path 'build/main.o' ! -path 'build/test/*' ! -path 'build/feature/*' ! -path '*.dSYM/*' | sort)
libs=()
if [[ $(uname -s) == Darwin ]]; then libs+=(-liconv); fi
cc -std=gnu11 -Isrc -Ibuild/gen -I. "$@" "${objects[@]}" "${libs[@]}" -o "$out"
