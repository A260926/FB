#!/bin/bash
# Build the integration test driver and run it over the malformed RAR samples,
# printing wall time, CPU time and peak RSS for each one.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${BUILD:-$ROOT/build-malformed}
cmake -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release -DBUILD_INTEGRATION_TESTS=ON \
      -DUSE_SYSTEM_BZ2=OFF -DUSE_SYSTEM_LZMA=OFF -DUSE_SYSTEM_ZLIB=OFF >/dev/null
cmake --build "$BUILD" -j4 --target unarr-test >/dev/null
for f in "$ROOT"/test/corpus/malformed/*.rar; do
  printf '%-22s %6s bytes  ' "$(basename "$f")" "$(wc -c < "$f" | tr -d ' ')"
  if [ "$(uname)" = Darwin ]; then
    /usr/bin/time -l "$BUILD/test/unarr-test" "$f" >/dev/null 2>"$BUILD/time.txt" || true
    awk '/real/{printf "real %ss user %ss  ", $1, $3} /maximum resident/{printf "maxrss %d KiB\n", $1/1024}' "$BUILD/time.txt"
  else
    /usr/bin/time -v "$BUILD/test/unarr-test" "$f" >/dev/null 2>"$BUILD/time.txt" || true
    awk -F': ' '/Elapsed/{printf "real %s  ", $2} /User time/{printf "user %ss  ", $2} /Maximum resident/{printf "maxrss %s KiB\n", $2}' "$BUILD/time.txt"
  fi
done
