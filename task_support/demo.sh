#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
test -s adpcm-stream.c
test -s adpcm-stream.h
test -s examples/crossblock.c
test -s tests/crossblock.c
mkdir -p .task-build/demo
for output in crossblock.raw crossblock.wav input.wav; do if [[ -e .task-build/demo/$output ]]; then unlink ".task-build/demo/$output"; fi; done
cc -std=c11 -O2 -I. adpcm-xq.c adpcm-lib.c adpcm-dns.c adpcm-stream.c -lm -o .task-build/adpcm-xq
cc -std=c11 -O2 -I. examples/crossblock.c adpcm-lib.c adpcm-dns.c adpcm-stream.c -lm -o .task-build/crossblock
.task-build/crossblock .task-build/demo
test -s .task-build/demo/input.wav
test -s .task-build/demo/crossblock.raw
.task-build/adpcm-xq -q -y -f -j2 -b8 .task-build/demo/input.wav .task-build/demo/crossblock.wav
test -s .task-build/demo/crossblock.wav
bash task_support/run.sh target
