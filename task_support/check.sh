#!/bin/sh
set -eu
build_dir=$(mktemp -d 2>/dev/null) || build_dir=$(mktemp -d "${TMPDIR:-/tmp}/nvg-check.XXXXXX")
trap 'rm -rf "$build_dir"' EXIT HUP INT TERM
${CC:-cc} -std=c99 -O2 -DNVG_NO_STB -Isrc src/nanovg.c task_support/baseline.c -lm -o "$build_dir/baseline"
"$build_dir/baseline"
${CC:-cc} -std=c99 -O2 -Isrc task_support/outline_probe.c -lm -o "$build_dir/outline_probe"
"$build_dir/outline_probe"
if [ "${1:-baseline}" = target ]; then
  echo "== task_support/text_path_test.c : nvgTextPath outline + interleaving observations =="
  ${CC:-cc} -std=c99 -O2 -DNVG_NO_STB -Isrc src/nanovg.c task_support/text_path_test.c -lm -o "$build_dir/text_path_test"
  "$build_dir/text_path_test"
fi
