#!/bin/bash
# Usage: rss_bench.sh <outdir> <args...>
D="$1"; shift
mkdir -p "$D"
BIN=/Volumes/UserFBWorkspace/questions/FS893CE199AB2EU70492R12123B154A8E0/attempts/20261211T164214691647Z/repo/build/validation/Source/fdtd3d
env -C "$D" "$BIN" "$@" > "$D/log" 2>&1 &
pid=$!
peak=0
while kill -0 $pid 2>/dev/null; do
  r=$(ps -o rss= -p $pid 2>/dev/null | tr -d ' ')
  [ -n "$r" ] || { sleep 0.001; continue; }
  if [ "$r" -gt "$peak" ]; then peak=$r; fi
  sleep 0.001
done
wait $pid; rc=$?
awk -v k="$peak" -v r="$rc" 'BEGIN{printf "peak_rss_kb=%d (%.3f MiB) rc=%d\n", k, k/1024, r}'
