#!/bin/sh
# Build the library and the xmlstream tool, then replay a generated order
# feed whole and in socket-sized pieces, and show peak memory for a small
# and a large export.
set -e
cd "$(dirname "$0")/.."
[ -f config.h ] || ./configure --disable-shared >/dev/null
make libmxml4.a >/dev/null
cc -O2 -o tools/xmlstream tools/xmlstream.c libmxml4.a -lpthread

work=${TMPDIR:-/tmp}/xmlstream.$$
mkdir -p "$work"
trap 'rm -rf "$work"' EXIT

python3 tools/gen-feed.py 3000 7 > "$work/feed.xml"
echo "== order feed, $(wc -c < "$work/feed.xml") bytes"
for mode in "" "--chunk 1" "--chunk 3" "--chunk 1460" "--random 1" "--random 2:5" "--random 3:64"; do
  printf '%-14s ' "${mode:-whole}"
  ./tools/xmlstream --digest $mode "$work/feed.xml" 2>&1 | tail -1
done

python3 tools/gen-feed.py 4000 11 0 > "$work/small.xml"
python3 tools/gen-feed.py 120000 11 0 > "$work/large.xml"
for f in small large; do
  if [ "$(uname)" = Darwin ]; then
    rss=$( { /usr/bin/time -l ./tools/xmlstream --digest "$work/$f.xml" >/dev/null; } 2>&1 | awk '/maximum resident/ {print int($1/1024)}')
  else
    rss=$( { /usr/bin/time -v ./tools/xmlstream --digest "$work/$f.xml" >/dev/null; } 2>&1 | awk '/Maximum resident/ {print $NF}')
  fi
  echo "== $f export, $(wc -c < "$work/$f.xml") bytes, peak RSS ${rss} KiB"
done
