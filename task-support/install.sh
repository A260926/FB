#!/bin/sh
set -eu
sh task-support/node22.sh npm ci --prefix task-support/tools --ignore-scripts --no-audit --no-fund --cache "${TMPDIR:-/tmp}/turbo-workbench-npm-cache"
if [ ! -e node_modules ]; then ln -s task-support/tools/node_modules node_modules; fi
