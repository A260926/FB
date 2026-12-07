#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
if [ ! -f .task-deps/node_modules/typescript/lib/typescript.js ]; then
 mkdir -p .task-deps
 tar -xzf vendor/node-deps.tar.gz -C .task-deps
fi
