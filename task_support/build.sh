#!/bin/bash
set -euo pipefail
mkdir -p .task-build
app_dir=$(mktemp -d .task-build/app.XXXXXX)
cflags=(-std=gnu99 -O2 -fcommon -I. -Isrc/h261 -include task_support/portable.h)
for src in src/h261/*.c; do
 case "$src" in */sys_win32.c|*/h261_main.c|*/h261_rtp.c) continue;; esac
 cc "${cflags[@]}" -c "$src" -o "$app_dir/$(basename "$src" .c).o"
done
cc "${cflags[@]}" -Dmain=h261_legacy_main -c src/h261/h261_main.c -o "$app_dir/h261_main.o"
cc "${cflags[@]}" -c task_support/clock.c -o "$app_dir/clock.o"
if [[ "$1" == target && -s src/h261/h261_rtp.c ]]; then
 cc "${cflags[@]}" -c src/h261/h261_rtp.c -o "$app_dir/h261_rtp.o"
fi
ar rcs "$app_dir/libh261.a" "$app_dir"/*.o
libs=("$app_dir/libh261.a" -lm)
cc "${cflags[@]}" task_support/baseline.c "${libs[@]}" -o .task-build/baseline
