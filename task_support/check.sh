#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash task_support/baseline.sh
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
find core/src/main/java -name '*.java' | sort > "$build/sources.txt"
javac --release 8 -d "$build" @"$build/sources.txt" task_support/ContractTest.java
java -ea -cp "$build" ContractTest | tee "$build/output"
grep -Fx CONTRACT_OK "$build/output"
