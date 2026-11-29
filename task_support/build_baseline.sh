#!/bin/bash
set -euo pipefail
mkdir -p .task-build
cc -std=gnu11 -D_GNU_SOURCE -O1 -fno-optimize-sibling-calls -I. task_support/baseline.c libhfuzz/instrument.c libhfuzz/memorycmp.c libhfcommon/files.c libhfcommon/log.c libhfcommon/util.c -pthread -lm -o .task-build/baseline
