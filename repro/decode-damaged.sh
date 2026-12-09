#!/usr/bin/env bash
# Decode the field samples in repro/samples with `flac -d -F` (keep going on errors),
# once from the file and once from a pipe, and print timing plus whether both outputs agree.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${BUILD_DIR:-$ROOT/repro/_build}"
if [ ! -x "$BUILD/src/flac/flac" ]; then
  cmake -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DWITH_OGG=OFF -DBUILD_CXXLIBS=OFF \
    -DBUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF -DBUILD_DOCS=OFF -DINSTALL_MANPAGES=OFF >/dev/null
  cmake --build "$BUILD" -j4 --target flacapp >/dev/null
fi
FLAC="$BUILD/src/flac/flac"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
now() { python3 -c 'import time; print(time.perf_counter())'; }
for f in "$ROOT"/repro/samples/*.flac; do
  b="$(basename "$f" .flac)"
  t0=$(now); "$FLAC" -s -d -F -f -o "$OUT/$b.file.wav" "$f" 2>/dev/null || true; t1=$(now)
  cat "$f" | "$FLAC" -s -d -F -f -o "$OUT/$b.pipe.wav" - 2>/dev/null || true; t2=$(now)
  size=$(wc -c < "$f")
  same=$(cmp -s "$OUT/$b.file.wav" "$OUT/$b.pipe.wav" && echo yes || echo NO)
  python3 - "$b" "$size" "$t0" "$t1" "$t2" "$same" <<'PY'
import sys
b, size, t0, t1, t2, same = sys.argv[1], int(sys.argv[2]), *map(float, sys.argv[3:6]), sys.argv[6]
mb = size / 1e6
print(f"{b:18s} {size:9d} B  file {1000*(t1-t0):8.1f} ms ({1000*(t1-t0)/mb:7.1f} ms/MB)  pipe {1000*(t2-t1):8.1f} ms  file==pipe: {same}")
PY
done
