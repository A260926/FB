#!/bin/bash
set -eu
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT
bash build-demo.sh "$temp/library.cjs"
node example.cjs "$temp/library.cjs"
