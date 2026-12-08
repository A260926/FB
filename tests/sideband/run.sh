#!/usr/bin/env bash
# Build libgit2 + the replay tool, then replay the recorded clone in
# tests/sideband/*.cap under several network chunkings.
#
#   tests/sideband/run.sh [capture...]
#
# For each chunking it prints whether the rendered "remote:" output
# matches rendering the whole progress stream in one call, and the
# peak heap held by libgit2 during the fetch.
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
build=${SIDEBAND_BUILD_DIR:-$root/build-sideband}
jobs=${JOBS:-4}

if [ ! -f "$build/libgit2.a" ] || [ -n "$(find "$root/src" "$root/include" -newer "$build/libgit2.a" -name '*.[ch]' -print -quit)" ]; then
	cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
		-DBUILD_TESTS=OFF -DBUILD_CLI=OFF -DBUILD_EXAMPLES=OFF -DUSE_SSH=OFF -DUSE_HTTPS=OFF \
		-DUSE_BUNDLED_ZLIB=ON -DREGEX_BACKEND=builtin -DUSE_HTTP_PARSER=builtin \
		-DUSE_GSSAPI=OFF -DUSE_NTLMCLIENT=OFF -DUSE_ICONV=OFF >"$build.cmake.log" 2>&1
	nice -n 10 cmake --build "$build" -j "$jobs" >"$build.make.log" 2>&1
fi

cc -O2 -DPROGRAM_NAME='"git2"' -I"$root/include" -I"$root/src/util" -I"$build/gen_headers" \
	-I"$root/src/cli" -o "$build/replay" "$root/tests/sideband/replay.c" "$root/src/cli/progress.c" \
	"$build/libgit2.a" -lpthread

caps=("$@")
[ ${#caps[@]} -gt 0 ] || caps=("$root"/tests/sideband/*.cap)

out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

for c in "${caps[@]}"; do
	name=$(basename "$c" .cap)
	"$build/replay" "$c" single >"$out/$name.single" 2>"$out/$name.single.err"
	for mode in whole fixed:1 fixed:1460 rand:1-4096:7; do
		"$build/replay" "$c" fetch "$mode" >"$out/$name.out" 2>"$out/$name.err" || true
		if cmp -s "$out/$name.single" "$out/$name.out"; then same=same; else same=DIFFERENT; fi
		printf '%s %-14s output=%s %s\n' "$name" "$mode" "$same" "$(tail -1 "$out/$name.err")"
	done
done
