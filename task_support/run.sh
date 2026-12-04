#!/bin/sh
set -eu
build=$(mktemp -d "${TMPDIR:-/tmp}/audio-soloud.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
"${CXX:-c++}" -std=c++17 -O2 -pthread -DWITH_NULL -Iinclude task_support/baseline.cpp src/core/*.cpp src/backend/null/soloud_null.cpp -o "$build/baseline"
"$build/baseline"
# Optional per-bus voice quota feature: PCM-vs-report acceptance suite.
"${CXX:-c++}" -std=c++17 -O2 -pthread -DWITH_NULL -Iinclude task_support/quota_test.cpp src/core/*.cpp src/backend/null/soloud_null.cpp -o "$build/quota_test"
"$build/quota_test"
