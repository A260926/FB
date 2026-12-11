#!/bin/sh
# Run one LULESH case. Usage: runcase.sh <binary> <outfile> <args...>
set -e
bin="$1"; out="$2"; shift 2
"$bin" "$@" > "$out" 2>&1
