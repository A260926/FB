#!/usr/bin/env bash
set -euo pipefail
out=$(mktemp -d "${TMPDIR:-/tmp}/task-audio.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
make -j2 -C convert-utility
node task_baseline/create-wave.mjs write "$out/in.wav"
convert-utility/alacconvert "$out/in.wav" "$out/packed.caf"
convert-utility/alacconvert "$out/packed.caf" "$out/decoded.caf"
node task_baseline/create-wave.mjs compare "$out/in.wav" "$out/decoded.caf"
printf '%s'\\n BASELINE_OK
