#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash task_support/run.sh target
cc -std=gnu11 -DHAVE_STDBOOL_H=1 -Ilibyara/include -Itask_support task_support/consumer.c .task-build/libyara.a -pthread -lm -o .task-build/consumer
.task-build/consumer
test -s examples/contiguous_scan.c
cc -std=gnu11 -DHAVE_STDBOOL_H=1 -Ilibyara/include -I. -Itask_support examples/contiguous_scan.c .task-build/libyara.a -pthread -lm -o .task-build/contiguous_scan
example_log=$(mktemp)
trap 'rm -f "$example_log"' EXIT
.task-build/contiguous_scan >"$example_log"
cat "$example_log"
grep -qx 'CONTIGUOUS_DEMO length=5002' "$example_log"
