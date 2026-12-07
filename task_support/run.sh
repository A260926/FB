#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
case "$1" in
 baseline) node --test tests/baseline.test.mjs ;;
 target) node --test tests/baseline.test.mjs; node task_support/regressions.mjs; node task_support/consumer.mjs; node task_support/browser.mjs target; node task_support/example-check.mjs ;;
 *) echo 'usage: bash task_support/run.sh baseline|target' >&2; exit 2 ;;
esac
