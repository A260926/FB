#!/bin/sh
set -eu
cc -O2 -std=c99 -Iinclude -Isrc -Itask_support task_support/api_smoke.c task_support/lsf_reference.c .task-build/libbcg729.a -lm -o .task-build/api_smoke
rm -f .task-build/reference.g729 .task-build/reference.pcm .task-build/reference.csv
.task-build/api_smoke .task-build/reference
test -s examples/lsf_search_demo.c
cc -O2 -std=c99 -Iinclude -Isrc -I. examples/lsf_search_demo.c .task-build/libbcg729.a -lm -o .task-build/lsf_demo
rm -f .task-build/demo.g729 .task-build/demo.pcm .task-build/demo.csv
.task-build/lsf_demo .task-build/demo
test -s .task-build/demo.g729
test -s .task-build/demo.pcm
test -s .task-build/demo.csv
cc -O2 -std=c99 -Iinclude -Isrc -Itask_support task_support/validate_demo.c task_support/lsf_reference.c .task-build/libbcg729.a -lm -o .task-build/validate_demo
.task-build/validate_demo .task-build/demo .task-build/reference
