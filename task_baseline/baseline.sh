#!/usr/bin/env bash
set -euo pipefail
out=$(mktemp -d "${TMPDIR:-/tmp}/task-audio.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
make -j2 -C libpd
cc -Isrc task_baseline/probe.c libpd/libpd.a -lm -pthread -o "$out/probe"
"$out/probe"
printf '%s'\\n BASELINE_OK
