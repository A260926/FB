#!/bin/sh
set -eu
root=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
for pair in iconv-lite:0.6.3 safer-buffer:2.1.2; do
  name=${pair%:*}
  version=${pair#*:}
  mkdir -p "$root/node_modules/$name"
  tar -xzf "$root/vendor/$name-$version.tgz" --strip-components=1 -C "$root/node_modules/$name"
done
