#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
build_dir=${TASK_BUILD_DIR:-.task-build}
case "$build_dir" in /*) ;; *) build_dir="$PWD/$build_dir" ;; esac
configure() {
  cmake -S . -B "$build_dir" -DBUILD_TESTS=OFF -DBUILD_CLI=OFF -DBUILD_EXAMPLES=OFF -DBUILD_SHARED_LIBS=OFF -DUSE_SSH=OFF -DUSE_HTTPS=OFF -DUSE_NTLMCLIENT=OFF -DUSE_GSSAPI=OFF -DUSE_ICONV=OFF -DUSE_BUNDLED_ZLIB=ON -DREGEX_BACKEND=builtin -DUSE_SHA1=CollisionDetection -DUSE_SHA256=builtin -DCMAKE_PROJECT_libgit2_INCLUDE="$PWD/task_support/build.cmake" -DTASK_PACK_TARGET="$1"
}
baseline() {
  mkdir -p "$build_dir/baseline-objects/pack"
  rm -f "$build_dir/baseline-objects/pack/"*.pack "$build_dir/baseline-objects/pack/"*.idx
  (cd "$build_dir/baseline-objects/pack" && "$build_dir/pack_baseline" "$OLDPWD/task_support/out_of_order.pack" "$build_dir/baseline-objects")
}
case "$mode" in
  baseline)
    configure OFF
    cmake --build "$build_dir" --target pack_baseline -j4
    baseline
    ;;
  target)
    test -s fuzzers/pack_graph_format.md
    test -s fuzzers/pack_graph/replay.cc
    test -s fuzzers/pack_graph/fuzzer.cc
    test -s task_tests/pack_graph_test.cc
    test -s examples/pack_graph.case
    configure ON
    cmake --build "$build_dir" --target pack_graph_replay pack_baseline -j4
    "$build_dir/pack_graph_replay" --self-test
    "$build_dir/pack_graph_replay" --replay examples/pack_graph.case
    mkdir -p "$build_dir/generated"
    "$build_dir/pack_graph_replay" --generate 99173 8 "$build_dir/generated"
    count=0
    for case_file in "$build_dir/generated"/*; do
      test -f "$case_file"
      "$build_dir/pack_graph_replay" --replay "$case_file"
      "$build_dir/pack_graph_replay" --mutate "$case_file" 27181 "$build_dir/mutated.case"
      "$build_dir/pack_graph_replay" --replay "$build_dir/mutated.case"
      count=$((count+1))
    done
    test "$count" -eq 8
    baseline
    ;;
  *) echo 'usage: bash task_support/run.sh baseline|target' >&2; exit 2 ;;
esac
