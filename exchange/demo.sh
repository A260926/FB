#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
sh "$root/exchange/build.sh" "$root" "$work" "$root/exchange/feed.c"
python3 -B "$root/exchange/reel.py" "$work/feed" "$work"
