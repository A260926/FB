#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mode=${1:-baseline}
case "$mode" in baseline|target) ;; *) exit 64;; esac
build=$(mktemp -d "${TMPDIR:-/tmp}/runtime-connect.XXXXXX")
trap 'rm -rf "$build"' EXIT HUP INT TERM
if [ "$mode" = target ]; then
  test -s tests/connect_race_test.cpp
  "${CXX:-c++}" -std=c++17 -O0 -pthread -I. tests/connect_race_test.cpp task_support/driver.cpp -o "$build/target"
  "$build/target" > "$build/target.log" 2>&1 || { cat "$build/target.log"; exit 1; }
  cat "$build/target.log"
  for group in test_schedule test_ownership test_http; do
    grep -Eq "^GROUP $group COMPLETE checks=[3-9][0-9]*$|^GROUP $group COMPLETE checks=[1-9][0-9]+$" "$build/target.log"
  done
  grep -qx 'TARGET_COMPLETE groups=3' "$build/target.log"
fi
"${CXX:-c++}" -std=c++17 -O0 -pthread -I. task_support/baseline.cpp -o "$build/baseline"
"$build/baseline"
