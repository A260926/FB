#!/bin/sh
# Build and run the per-bus voice quota acceptance test (NULLDRIVER, PCM checks).
set -eu
build=$(mktemp -d "${TMPDIR:-/tmp}/audio-soloud-quota.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
"${CXX:-c++}" -std=c++17 -O2 -pthread -DWITH_NULL -Iinclude \
	task_support/quota_test.cpp src/core/*.cpp src/backend/null/soloud_null.cpp \
	-o "$build/quota_test"
"$build/quota_test"
