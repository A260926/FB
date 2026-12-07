#!/bin/sh
set -eu
build_dir=$(mktemp -d "${TMPDIR:-/tmp}/libtsm-base.XXXXXX")
trap 'rm -rf "$build_dir"' EXIT HUP INT TERM
${CC:-cc} -std=gnu99 -D_GNU_SOURCE -D_POSIX_C_SOURCE=200809L -Isrc/tsm -Isrc/shared -Iexternal -Iexternal/wcwidth src/tsm/tsm-render.c src/tsm/tsm-screen.c src/tsm/tsm-selection.c src/tsm/tsm-unicode.c src/tsm/tsm-vte-charsets.c src/tsm/tsm-vte.c src/shared/shl-htable.c external/wcwidth/wcwidth.c workbench/baseline.c -o "$build_dir/probe"
"$build_dir/probe" > workbench/baseline.log
cat workbench/baseline.log
