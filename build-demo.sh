#!/bin/bash
set -eu
tools=${SUBTITLE_DEMO_TOOLS:-"$PWD/.demo-tools"}
export GOMAXPROCS=2
export NODE_PATH="$tools/node_modules"
"$tools/node_modules/.bin/esbuild" src/index.ts --bundle --platform=node --format=cjs --outfile="$1"
