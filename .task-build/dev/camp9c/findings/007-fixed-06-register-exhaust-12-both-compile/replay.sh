#!/bin/sh
# Auto-generated ABI fuzz replay witness: fixed-06-register-exhaust-12
# Self-contained package: move this directory anywhere and
# run ./replay.sh.  It replays case.abi through the
# abi-fuzz tool (deterministic regeneration, no RNG).
set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
AF_FUZZ_TOOL="/Volumes/UserFBWorkspace/questions/FSD150D74B61BDU54421R019A79EC750/attempts/20261203T173040963998Z/repo/.task-build/.task-build/abi-fuzz"
if [ -x "$AF_FUZZ_TOOL" ]; then
  exec "$AF_FUZZ_TOOL" --replay "$HERE/case.abi"
fi
CC="${CC:-cc}"
ROOT="/Volumes/UserFBWorkspace/questions/FSD150D74B61BDU54421R019A79EC750/attempts/20261203T173040963998Z/repo/.task-build"
"$CC" -std=c11 -O1 -g -I"$ROOT/.task-build/ffi/include" \
  "$HERE/af_native.c" "$HERE/af_worker.c" "$ROOT/.task-build/ffi/.libs/libffi.a" \
  -o "$HERE/replay-worker"
"$HERE/replay-worker" > "$HERE/replay-run.log" 2>&1 || true
cat "$HERE/replay-run.log"
if grep -q '^AFDIFF' "$HERE/replay-run.log"; then exit 1; fi
