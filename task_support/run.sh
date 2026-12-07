#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode="${1:-baseline}"
case "$mode" in baseline|target) ;; *) exit 2;; esac
bash task_support/install.sh
node task_support/build.mjs
if [ "$mode" = baseline ]; then
  NODE_PATH="$PWD/.task-deps/node_modules" node task_support/baseline.mjs
else
  NODE_PATH="$PWD/.task-deps/node_modules" node task_support/target-runner.mjs | tee .task-build/target.log
  grep -qx 'TARGET_OK merge,orphan,interaction,lifecycle,compatibility' .task-build/target.log
fi
