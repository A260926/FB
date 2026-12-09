#!/bin/sh
BIN="$1"; shift
for args in "$@"; do
  echo "== $args"
  "$BIN" $args | grep -E "Iteration count|Final Origin Energy|MaxRelDiff"
done
