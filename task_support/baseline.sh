#!/bin/bash
set -euo pipefail
cc -Isrc -Itask_support task_support/fixture.c task_support/baseline.c .task-build/src/.libs/libsox.a -lm -o .task-build/baseline
.task-build/baseline
