#!/bin/bash
set -euo pipefail
cc -Werror=implicit-function-declaration -Isrc -Itask_support task_support/fixture.c task_support/api_consumer.c .task-build/src/.libs/libsox.a -lm -o .task-build/api_consumer
.task-build/api_consumer
test -s examples/render_worker.c
test -s examples/render_session.cpp
cc -Isrc examples/render_worker.c .task-build/src/.libs/libsox.a -lm -o .task-build/render_worker
c++ -std=c++17 examples/render_session.cpp -o .task-build/example
rm -f .task-build/example.pcm
.task-build/example .task-build/render_worker .task-build/example.pcm
test -s .task-build/example.pcm
test "$(wc -c < .task-build/example.pcm)" -ge 128
cc -Isrc -I. task_support/driver.c tests/render_session_cases.c .task-build/src/.libs/libsox.a -lm -o .task-build/target
