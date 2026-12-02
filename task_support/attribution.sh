#!/bin/sh
# Builds and runs the reverse hull attribution unit tests, the async
# generation-lifecycle tests and the end-to-end V-HACD demo. The demo writes
# build/attribution_colored.ply and build/attribution_colored.obj.
set -eu
cd "$(dirname "$0")/.."

CXX=${CXX:-c++}
mkdir -p build

"$CXX" -std=c++17 -O1 -Wall -Wextra -pthread -Iinclude \
    tests/test_attribution.cpp -o build/test_attribution
"$CXX" -std=c++17 -O1 -Wall -Wextra -pthread -Iinclude \
    tests/test_async.cpp -o build/test_async
"$CXX" -std=c++17 -O1 -Wall -Wextra -pthread -Iinclude \
    example/attribution_demo.cpp -o build/attribution_demo

build/test_attribution
build/test_async
build/attribution_demo
