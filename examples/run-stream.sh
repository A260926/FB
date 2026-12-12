#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT
tsc=${TSC_JS:-"$PWD/node_modules/typescript/bin/tsc"}
mkdir -p "$temp/empty-types" "$temp/dist"
node --max-old-space-size=88 --max-semi-space-size=3 "$tsc" --ignoreConfig --strict --module esnext --moduleResolution bundler --target esnext --lib esnext \
  --typeRoots "$temp/empty-types" --rootDir src --outDir "$temp/dist" src/index.ts
printf '%s\n' '{"type":"module"}' > "$temp/dist/package.json"
node examples/check-stream.cjs "$temp/dist/index.js"
