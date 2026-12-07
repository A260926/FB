#!/bin/sh
set -eu
npm ci --prefix task-support/tools --ignore-scripts --no-audit --no-fund --cache "${TMPDIR:-/tmp}/pjax-workbench-npm-cache"
if [ ! -e node_modules ]; then ln -s task-support/tools/node_modules node_modules; fi
