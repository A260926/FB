set -eu
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT HUP INT TERM
awk '/Win32 .*device/ {exit}
    /#include <windows.h>|#include <tchar.h>/ {next}
    { print }' mini3d.c > "$build/core.inc"
"${CC:-cc}" -std=c99 -O2 -I"$build" task_support/baseline.c -lm -o "$build/run"
"$build/run"
