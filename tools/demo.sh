#!/usr/bin/env bash
# Build tools/lzstream and replay a few damaged-stream cases that were reported from the field.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${DEMO_DIR:-$ROOT/build/demo}"
mkdir -p "$OUT"
CXX="${CXX:-clang++}"
SRCS="$ROOT/lzhamdecomp/*.cpp $ROOT/lzhamcomp/lzham_lzbase.cpp $ROOT/lzhamcomp/lzham_lzcomp.cpp $ROOT/lzhamcomp/lzham_lzcomp_internal.cpp \
      $ROOT/lzhamcomp/lzham_lzcomp_state.cpp $ROOT/lzhamcomp/lzham_match_accel.cpp $ROOT/lzhamcomp/lzham_pthreads_threading.cpp $ROOT/lzhamlib/lzham_lib.cpp"
# shellcheck disable=SC2086
$CXX -std=c++11 -O2 -fno-strict-aliasing -w -I"$ROOT/include" -I"$ROOT/lzhamdecomp" -I"$ROOT/lzhamcomp" $SRCS "$ROOT/tools/lzstream.cpp" -o "$OUT/lzstream" -lpthread || exit 1
Z="$OUT/lzstream"
SAMPLE="$ROOT/lzhamtest/lzhamtest.cpp"
ORIG=$(wc -c < "$SAMPLE" | tr -d ' ')
"$Z" c 15 "$SAMPLE" "$OUT/sample.lzh" >/dev/null || exit 1
CLEN=$(wc -c < "$OUT/sample.lzh" | tr -d ' ')
echo "sample: $ORIG bytes, compressed $CLEN bytes (dict 2^15)"

echo "== intact stream"
"$Z" d 15 "$OUT/sample.lzh" "$OUT/sample.out" && cmp -s "$OUT/sample.out" "$SAMPLE" && echo "round trip ok"

echo "== stream cut short (download interrupted), streaming decode with a 4 MiB safety cap"
for cut in $((CLEN / 3)) $((CLEN - 2)); do
  head -c "$cut" "$OUT/sample.lzh" > "$OUT/cut.lzh"
  printf 'cut at %-6s ' "$cut"; "$Z" d 15 "$OUT/cut.lzh" "$OUT/cut.out" -cap 4194304 | tr '\n' ' '; echo
  printf 'cut at %-6s ' "$cut"; "$Z" d 15 "$OUT/cut.lzh" "$OUT/cut.out" -cap 4194304 -noadler | tr '\n' ' '; echo "(no adler check)"
done

echo "== single corrupted byte, streaming vs unbuffered"
for pos in 1500 2400 3100 5200; do
  python3 - "$OUT/sample.lzh" "$OUT/bad.lzh" "$pos" <<'EOF'
import sys
b = bytearray(open(sys.argv[1], 'rb').read()); p = int(sys.argv[3]) % len(b); b[p] ^= 0x10
open(sys.argv[2], 'wb').write(b)
EOF
  printf 'byte %-5s streaming:  ' "$pos"; "$Z" d 15 "$OUT/bad.lzh" "$OUT/bad.out" -cap 4194304 | tr '\n' ' '; echo
  printf 'byte %-5s unbuffered: ' "$pos"; "$Z" d 15 "$OUT/bad.lzh" "$OUT/bad.out" -u -cap $((ORIG * 2)) | tr '\n' ' '; echo
done
exit 0
