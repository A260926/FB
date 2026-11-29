#!/bin/bash
set -euo pipefail
cc -std=c11 -O2 -I. examples/masked_stream.c .task-build/libtiny_masked.a -o .task-build/example
rm -f .task-build/demo.out
.task-build/example > .task-build/demo.out
cat .task-build/demo.out
grep -Fx 'MASKED_DEMO ctr_split_equal=1 rng_failure_atomic=1 recovered=1' .task-build/demo.out
