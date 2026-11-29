#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
case "$mode" in baseline|target) ;; *) exit 2;; esac
if [ "$mode" = target ] && [ ! -s test/yv12_target.c ]; then echo 'Missing test/yv12_target.c' >&2; exit 2; fi
build=$(mktemp -d "${TMPDIR:-/tmp}/task-build.XXXXXX")
trap 'rm -rf "$build"' EXIT
mkdir -p .task-output
cc=${CC:-cc}
objects=()
while IFS= read -r src; do
 test -s "$src"
 obj="$build/$(basename "${src%.c}").o"
 "$cc" -std=c99 -O1 -fno-strict-aliasing -DHAVE_CONFIG_H -Itask_support -Ipixman -c "$src" -o "$obj"
 objects+=("$obj")
done < task_support/sources.list
"$cc" -std=c99 -O1 -Itask_support -Ipixman task_support/baseline.c "${objects[@]}" -lm -pthread -o "$build/baseline"
"$build/baseline" .task-output/baseline.ppm
if [ "$mode" = target ]; then
 "$cc" -std=c99 -O1 -I. -Itask_support -Ipixman task_support/harness.c test/yv12_target.c "${objects[@]}" -lm -pthread -o "$build/target"
 "$build/target"
fi
