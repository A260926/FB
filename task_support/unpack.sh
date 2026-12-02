#!/bin/bash
# Build and run the incremental packed-bitstream unpacker test.
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S task_support -B .task-build/codec -DCMAKE_BUILD_TYPE=Release
cmake --build .task-build/codec --parallel 2
.task-build/codec/unpack_test
