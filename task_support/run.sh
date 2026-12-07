#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mode=${1:-baseline}
case "$mode" in baseline|target) ;; *) exit 64;; esac
build=$(mktemp -d "${TMPDIR:-/tmp}/runtime-dav-build.XXXXXX")
trap 'rm -rf "$build"' EXIT HUP INT TERM
if [ "$mode" = target ]; then test -s tests/dav_locks_test.c; fi
"${CC:-cc}" -std=c11 -D_DEFAULT_SOURCE -DNO_SSL -DNO_CGI -pthread -Iinclude -I. -c src/civetweb.c -o "$build/civetweb.o"
if [ "$mode" = target ]; then
  "${CC:-cc}" -std=c11 -D_DEFAULT_SOURCE -pthread -Iinclude -I. tests/dav_locks_test.c task_support/driver.c "$build/civetweb.o" -lm -o "$build/target"
  "$build/target" > "$build/target.log" 2>&1 || { cat "$build/target.log"; exit 1; }
  cat "$build/target.log"
  for group in test_scope test_mutations test_lifecycle; do
    grep -Eq "^GROUP $group COMPLETE checks=[3-9][0-9]*$|^GROUP $group COMPLETE checks=[1-9][0-9]+$" "$build/target.log"
  done
  grep -qx 'TARGET_COMPLETE groups=3' "$build/target.log"
fi
"${CC:-cc}" -std=c11 -D_DEFAULT_SOURCE -pthread -Iinclude task_support/baseline.c "$build/civetweb.o" -lm -o "$build/baseline"
"$build/baseline"
