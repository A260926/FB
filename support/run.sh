#!/bin/sh
set -eu
mode="${1:-baseline}"
case "$mode" in
 baseline) test -f support/baseline/main.swift ;;
 demo) test -f support/demo/main.swift ;;
 target) test -f Tests/AdaptiveSizing/main.swift || { echo 'Required Tests/AdaptiveSizing/main.swift missing' >&2; exit 2; } ;;
 *) echo 'use baseline, demo or target' >&2; exit 2 ;;
esac
export SCENARIO_MODE="$mode"
export CLANG_MODULE_CACHE_PATH="$PWD/.task-cache/clang"
export SWIFTPM_MODULECACHE_OVERRIDE="$PWD/.task-cache/swift"
swift build --disable-sandbox --cache-path "$PWD/.task-cache/package" --scratch-path "$PWD/.task-build" --product Scenario
shift || true
exec .task-build/debug/Scenario "$@"
