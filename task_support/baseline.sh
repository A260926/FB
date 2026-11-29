#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
find core/src/main/java -name '*.java' | sort > "$build/sources.txt"
javac --release 8 -d "$build" @"$build/sources.txt" task_support/Baseline.java
java -cp "$build" Baseline
