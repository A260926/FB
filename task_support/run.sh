#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mode=${1:-baseline}
case "$mode" in baseline|target) ;; *) exit 2 ;; esac
if [ "$mode" = target ]; then
  test -f src/DiagnosticTracker.cxx
  test -f test/unit/testDiagnosticTracker.cxx
fi
build=$(mktemp -d "${TMPDIR:-/tmp}/workbench-build.XXXXXX")
trap 'rm -rf "$build"' EXIT HUP INT TERM
cp -R include src test "$build/"
cp task_support/baseline.cxx "$build/test/unit/testBaseline.cxx"
if [ -f src/DiagnosticTracker.cxx ]; then
  printf '\nTESTEDOBJ += DiagnosticTracker.o\n' >> "$build/test/unit/makefile"
fi
make -C "$build/test/unit" -j2 > "$build/build.log" 2>&1 || { cat "$build/build.log"; exit 1; }
"$build/test/unit/unitTest" '[author]'
if [ "$mode" = target ]; then
  "$build/test/unit/unitTest" '[diagnostics]'
fi
