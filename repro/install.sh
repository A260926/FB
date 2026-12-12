#!/usr/bin/env bash
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
for archive in vendor/*.tgz; do
    name=${archive##*/}
    name=${name%-*.tgz}
    mkdir -p "node_modules/$name"
    tar xzf "$archive" -C "node_modules/$name" --strip-components 1
done
