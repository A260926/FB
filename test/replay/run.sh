#!/bin/sh
# Build the replay tool against lib/packet_mosq.c (broker build) and replay
# sample captures with different arrival patterns.
set -e
D="$(cd "$(dirname "$0")" && pwd)"
R="$D/../.."
B="${TMPDIR:-/tmp}/mosq-replay.$$"
mkdir -p "$B"
trap 'rm -rf "$B"' EXIT
${CC:-cc} -O2 -std=gnu99 -w -DWITH_BROKER -I"$D/stubinc" -I"$R" -I"$R/lib" -I"$R/include" -I"$R/src" -I"$R/libcommon" -I"$R/deps" \
	"$D/replay.c" "$R/lib/packet_mosq.c" -o "$B/replay"
python3 "$D/mkcapture.py" "$B"

echo "== sample.bin, same bytes delivered in different pieces"
"$B/replay" check "$B/sample.bin" 5 whole fixed:1 fixed:2 fixed:3 fixed:1460 rand:1:16:1 rand:1:1500:2

echo "== backlog.bin, CPU throughput by arrival size"
for plan in fixed:1460 rand:16384:65536:3 rand:65536:262144:3; do
	printf '%-22s ' "$plan"
	"$B/replay" bench "$B/backlog.bin" 5 "$plan" 3
done
