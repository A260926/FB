#!/bin/bash
set -euo pipefail
test -s libhfuzz/cmpfeedback.h
test -s libhfuzz/cmpfeedback.c
test -s examples/cmpfeedback_replay.c
cc -std=gnu11 -D_GNU_SOURCE -O1 -I. -c fuzz.c -o .task-build/fuzz.o
nm -u .task-build/fuzz.o | grep -Eq '_?hfCmpFeedbackMerge$'
objects=()
for src in libhfuzz/instrument.c libhfuzz/memorycmp.c libhfuzz/cmpfeedback.c libhfcommon/files.c libhfcommon/log.c libhfcommon/util.c; do
  obj=.task-build/$(basename "$src" .c).o
  cc -std=gnu11 -D_GNU_SOURCE -O1 -fno-optimize-sibling-calls -I. -c "$src" -o "$obj"
  objects+=("$obj")
done
cc -std=gnu11 -D_GNU_SOURCE -O1 -I. task_support/api_consumer.c "${objects[@]}" -pthread -lm -o .task-build/api_consumer
.task-build/api_consumer
cc -std=gnu11 -D_GNU_SOURCE -O1 -I. examples/cmpfeedback_replay.c "${objects[@]}" -pthread -lm -o .task-build/example
example_dir=$(mktemp -d)
trap 'rm -rf "$example_dir"' EXIT
.task-build/example "$example_dir/transcript.txt"
test -s "$example_dir/transcript.txt"
grep -qx 'cmp_frontier_ok' "$example_dir/transcript.txt"
cat "$example_dir/transcript.txt"
cc -std=gnu11 -D_GNU_SOURCE -O1 -I. task_support/driver.c checks/cmpfeedback_tests.c "${objects[@]}" -pthread -lm -o .task-build/target
