#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
compiler=${CC:-cc}
engine=(src-separate/*.c)
case ${1:-baseline} in
  baseline)
    "$compiler" -std=c99 -Isrc-separate "${engine[@]}" task_support/baseline.c -lm -o "$build/baseline"
    exec_file="$build/baseline"
    ;;
  target)
    bash task_support/run.sh baseline
    if [[ ! -f task_support/revocable_views_test.c ]]; then
      echo "missing task_support/revocable_views_test.c" >&2
      exit 1
    fi
    "$compiler" -std=c99 -Isrc-separate "${engine[@]}" task_support/revocable_views_test.c -lm -o "$build/revocable"
    exec_file="$build/revocable"
    ;;
  *)
    echo "usage: $0 {baseline|target}" >&2
    exit 2
    ;;
esac
"$exec_file"
