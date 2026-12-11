#!/bin/sh
# Reproduce reported problems with damaged InstallShield cabinets.
#
#   test/malformed/check.sh
#
# 1. Builds an ASan/UBSan unshield in build-asan/ and extracts every sample
#    under test/malformed/samples/ (each sample directory holds a data1.cab and
#    optionally a data1.hdr; a file named "old" selects the -O code path).
# 2. Builds a release unshield in build-release/ and prints the peak memory
#    used while extracting the Baldur's Gate patch cabinet from test/v0.
set -u
cd "$(dirname "$0")/../.."
ROOT=$(pwd)
JOBS=${JOBS:-4}

cmake -S . -B build-asan -DUSE_OUR_OWN_MD5=ON -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -O1 -g" >/dev/null &&
  cmake --build build-asan --target unshield -j "$JOBS" >/dev/null || exit 2
cmake -S . -B build-release -DUSE_OUR_OWN_MD5=ON -DCMAKE_BUILD_TYPE=Release >/dev/null &&
  cmake --build build-release --target unshield -j "$JOBS" >/dev/null || exit 2

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
export ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1

fail=0
for s in test/malformed/samples/*/; do
  name=$(basename "$s")
  opt=""
  [ -f "$s/old" ] && opt="-O"
  rm -rf "$TMP/out"
  build-asan/src/unshield -d "$TMP/out" $opt x "$s/data1.cab" >/dev/null 2>"$TMP/err"
  rc=$?
  if grep -q -e "ERROR: AddressSanitizer" -e "runtime error:" "$TMP/err" || [ $rc -gt 1 ]; then
    echo "FAIL $name (exit $rc): $(grep -m1 -e 'ERROR: AddressSanitizer' -e 'runtime error:' "$TMP/err")"
    fail=$((fail + 1))
  else
    echo "ok   $name (exit $rc)"
  fi
done

mkdir -p "$TMP/bg"
(cd "$TMP/bg" && unzip -q "$ROOT/test/v0/baldurs_gate_patch_v1_1_4315_international/test_data.zip")
if [ "$(uname)" = Darwin ]; then
  /usr/bin/time -l build-release/src/unshield -d "$TMP/bg/out" x "$TMP/bg/data1.cab" >/dev/null 2>"$TMP/time"
  rss=$(awk '/maximum resident set size/ {print $1}' "$TMP/time")
else
  /usr/bin/time -v build-release/src/unshield -d "$TMP/bg/out" x "$TMP/bg/data1.cab" >/dev/null 2>"$TMP/time"
  rss=$(( $(awk -F: '/Maximum resident set size/ {print $2}' "$TMP/time") * 1024 ))
fi
echo "baldurs gate cabinet: $(ls -l "$TMP/bg/data1.cab" | awk '{print $5}') bytes, peak RSS $rss bytes"
echo "$fail damaged sample(s) crashed"
[ $fail -eq 0 ]
