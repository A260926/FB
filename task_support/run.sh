#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
case "${1:-baseline}" in
  baseline) node --test task_support/baseline.test.cjs ;;
  target)
    test -f task_support/fold_edits.test.cjs
    node --test task_support/baseline.test.cjs task_support/fold_edits.test.cjs ;;
  *) exit 2 ;;
esac
