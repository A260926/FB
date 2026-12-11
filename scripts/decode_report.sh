#!/usr/bin/env bash
# Decode every .drc under a directory with draco_decoder and report the exit
# status and peak resident memory of each run.
#   scripts/decode_report.sh [dir-with-drc-files]   (default: testdata/malformed)
set -u
root="$(cd "$(dirname "$0")/.." && pwd)"
dir="${1:-$root/testdata/malformed}"
build="${DRACO_BUILD_DIR:-$root/build-report}"
if [ ! -x "$build/draco_decoder" ]; then
  cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release >"$build.cmake.log" 2>&1 &&
    cmake --build "$build" --target draco_decoder -j "${JOBS:-2}" >"$build.build.log" 2>&1 ||
    { echo "build failed, see $build.build.log" >&2; exit 2; }
fi
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
printf '%-40s %6s %10s\n' file exit peak_MiB
for f in "$dir"/*.drc; do
  /usr/bin/time -l "$build/draco_decoder" -i "$f" -o "$out/o.ply" >"$out/log" 2>"$out/time"
  rc=$?
  rss=$(awk '/maximum resident/ {printf "%.1f", $1/1048576}' "$out/time")
  printf '%-40s %6s %10s\n' "$(basename "$f")" "$rc" "$rss"
  rm -f "$out/o.ply"
done
