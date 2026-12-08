#!/bin/sh
# Replays the frames collected under samples/ (ASan + UBSan build), then measures throughput and per-context memory.
set -u
D=$(cd "$(dirname "$0")" && pwd); L="$D/../../lib"; B="$D/out"; mkdir -p "$B"
SRC="$D/replay.c $L/lz4.c $L/lz4frame.c $L/lz4hc.c $L/xxhash.c"
cc -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -I"$L" $SRC -o "$B/replay_asan" || exit 1
cc -O2 -I"$L" $SRC -o "$B/replay" || exit 1
for f in "$D"/samples/*.lz4; do
  for m in whole hint 7; do
    ASAN_OPTIONS=detect_leaks=0 "$B/replay_asan" decode "$f" $m 2>"$B/last.err" || { echo "$(basename "$f") [$m] CRASHED:"; grep -m3 "ERROR:\|#[0-9] .*lz4frame" "$B/last.err"; }
  done
done
"$B/replay" bench
"$B/replay" mem
