#!/usr/bin/env bash
set -euo pipefail
out=$(mktemp -d "${TMPDIR:-/tmp}/task-audio.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
cmake -S . -B "$out" -DENABLE_EXTERNAL_LIBS=OFF -DENABLE_MPEG=OFF -DBUILD_PROGRAMS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF
cmake --build "$out" -j 2
cc -Iinclude -I"$out/include" task_baseline/probe.c "$out/libsndfile.a" -lm -o "$out/probe"
"$out/probe" "$out/record.sds"
printf '%s'\\n BASELINE_OK
