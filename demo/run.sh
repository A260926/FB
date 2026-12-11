#!/bin/sh
# Build demo/replay against the library sources and replay demo/session.vt
# twice: once in a single write, once the way a pty reader delivers it.
set -e
cd "$(dirname "$0")/.."
out=$(mktemp -d)
cc -O2 -std=c99 -Iinclude -Isrc src/*.c demo/replay.c -o "$out/replay"
"$out/replay" demo/session.vt > "$out/whole.txt"
"$out/replay" -b 7 demo/session.vt > "$out/pieces.txt"
if cmp -s "$out/whole.txt" "$out/pieces.txt"; then
  echo "screens match"
else
  echo "screens differ:"
  diff "$out/whole.txt" "$out/pieces.txt" || true
fi
rm -rf "$out"
