#!/usr/bin/env bash
#
# End-to-end check for the optional -j parallel mode of the alacconvert CLI:
# the same WAV encoded with the default serial path, -j 1 and -j 4 must produce
# byte-identical CAF files; the parallel output must decode back to the exact
# source PCM.  Covers the task baseline 5.1/16-bit stream and an 8ch/24-bit
# stream with a short final packet.
#
# Usage: bash tests/e2e_converter.sh
set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CONV="$REPO/convert-utility/alacconvert"
WD="$REPO/tests/build/e2e"

mkdir -p "$WD"

echo "==> Building alacconvert (and libalac)"
make -C "$REPO/convert-utility" >/dev/null

echo "==> Generating 5.1 16-bit baseline-style WAV"
node "$REPO/task_baseline/create-wave.mjs" write "$WD/base51.wav"

echo "==> Encoding 5.1/16: serial / -j 1 / -j 4"
"$CONV" "$WD/base51.wav" "$WD/base_ser.caf"
"$CONV" "$WD/base51.wav" "$WD/base_j1.caf"  -j 1
"$CONV" "$WD/base51.wav" "$WD/base_j4.caf"  -j 4
cmp "$WD/base_ser.caf" "$WD/base_j1.caf"
cmp "$WD/base_ser.caf" "$WD/base_j4.caf"
echo "    CAF files byte-identical (serial == -j 1 == -j 4)"

echo "==> Decoding parallel 5.1 CAF and comparing PCM"
"$CONV" "$WD/base_j4.caf" "$WD/base_dec.caf"
node "$REPO/task_baseline/create-wave.mjs" compare "$WD/base51.wav" "$WD/base_dec.caf"

echo "==> Generating 8ch/24-bit WAV (4200 frames -> short last packet)"
node "$REPO/tests/make_wave.mjs" write "$WD/ch8_24.wav" 8 24 4200

echo "==> Encoding 8ch/24: serial vs -j 4"
"$CONV" "$WD/ch8_24.wav" "$WD/ch8_ser.caf"
"$CONV" "$WD/ch8_24.wav" "$WD/ch8_j4.caf"  -j 4
cmp "$WD/ch8_ser.caf" "$WD/ch8_j4.caf"
echo "    8ch/24 CAF files byte-identical (serial == -j 4)"

echo "==> Decoding parallel 8ch/24 CAF and comparing PCM"
"$CONV" "$WD/ch8_j4.caf" "$WD/ch8_dec.caf"
node "$REPO/tests/make_wave.mjs" compare "$WD/ch8_24.wav" "$WD/ch8_dec.caf"

echo
echo "E2E CONVERTER CHECKS OK"
