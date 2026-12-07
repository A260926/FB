#!/bin/sh
set -eu
mkdir -p .task-build
case "${1:-}" in
 baseline)
  "${CXX:-c++}" -std=c++17 -pthread -O0 -I. task_support/baseline.cpp -o .task-build/baseline
  .task-build/baseline
  ;;
 target)
  test -f upload_replay_test.cpp || { echo 'missing upload_replay_test.cpp' >&2; exit 2; }
  "${CXX:-c++}" -std=c++17 -pthread -O0 -I. upload_replay_test.cpp -o .task-build/upload-replay
  .task-build/upload-replay > .task-build/target.log
  cat .task-build/target.log
  for marker in UPLOAD_REPLAY_CHAIN_OK UPLOAD_REPLAY_EXPECT_OK UPLOAD_REPLAY_CLEANUP_OK; do
   grep -qx "$marker" .task-build/target.log || { echo "missing $marker" >&2; exit 3; }
  done
  sh task_support/check.sh baseline
  ;;
 *) echo 'use baseline or target' >&2; exit 2 ;;
esac
