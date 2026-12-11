#!/usr/bin/env bash
# Nightly dictionary build timings on three key sets of similar size:
#   paths    - object-store paths under one deep directory
#   versions - short ids followed by the same long version suffix
#   short    - many short ids
# Usage: examples/long-keys/run.sh [build-dir]   (default: ./build)
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
build=${1:-"$root/build"}
tool="$build/marisa-build"
if [ ! -x "$tool" ]; then
  cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF >/dev/null
  cmake --build "$build" -j 2 --target marisa-build >/dev/null
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

awk 'BEGIN {
  srand(7);
  dir = "s3://media-archive";
  for (d = 0; d < 60; d++) dir = dir sprintf("/tenant-%04d-region-eu-central-1-shard", d * 37 % 1000);
  for (i = 0; i < 20000; i++) printf "%s/obj-%08x.bin\n", dir, int(rand() * 4294967295);
}' > "$work/paths.txt"

awk 'BEGIN {
  srand(11);
  suffix = "";
  for (d = 0; d < 50; d++) suffix = suffix sprintf("@build-%03d+git.sha.0123456789abcdef", d);
  for (i = 0; i < 20000; i++) printf "pkg-%06x%s\n", int(rand() * 16777215), suffix;
}' > "$work/versions.txt"

awk 'BEGIN {
  srand(13);
  for (i = 0; i < 300000; i++) printf "%x\n", int(rand() * 1048575);
}' > "$work/short.txt"

for name in paths versions short; do
  file="$work/$name.txt"
  bytes=$(wc -c < "$file" | tr -d ' ')
  lines=$(wc -l < "$file" | tr -d ' ')
  TIMEFORMAT='%3R'
  secs=$( { time "$tool" -o "$work/$name.dic" "$file" 2>/dev/null; } 2>&1 )
  printf '%-9s keys=%-7s input_bytes=%-10s build_seconds=%s\n' "$name" "$lines" "$bytes" "$secs"
done
