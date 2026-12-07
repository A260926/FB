#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
test -s examples/capture_drag.cpp
c++ -std=c++20 -pthread -Iinclude -Isrc task_support/consumer.cpp .task-build/upstream/libftxui-component.a .task-build/upstream/libftxui-dom.a .task-build/upstream/libftxui-screen.a -o .task-build/consumer
c++ -std=c++20 -pthread -Iinclude -Isrc examples/capture_drag.cpp .task-build/upstream/libftxui-component.a .task-build/upstream/libftxui-dom.a .task-build/upstream/libftxui-screen.a -o .task-build/demo
rm -f .task-build/consumer.log .task-build/demo.log
.task-build/consumer > .task-build/consumer.log 2>&1
cat .task-build/consumer.log
grep -q '^CONSUMER_OK owner route false keyboard detach generation lifetime$' .task-build/consumer.log
.task-build/demo --replay > .task-build/demo.log 2>&1
cat .task-build/demo.log
grep -q '^CAPTURE_DEMO_OK$' .task-build/demo.log
printf 'APP_TARGET_COMPLETE\n'
