#!/bin/sh
set -eu
exec sh task-support/node22.sh sh -ec 'node_modules/.bin/rollup -c && node task-support/baseline.mjs'
