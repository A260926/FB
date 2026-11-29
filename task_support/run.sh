#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
build_dir=${TASK_BUILD_DIR:-.task-build}
cmake -S . -B "$build_dir" -DWITH_SIMD=OFF -DWITH_TURBOJPEG=OFF -DENABLE_SHARED=OFF -DENABLE_STATIC=ON
cmake --build "$build_dir" --target cjpeg-static djpeg-static -j4
baseline() {
  "$build_dir/cjpeg-static" -dct int -quality 85 -outfile "$build_dir/sequential.jpg" testimages/testorig.ppm
  "$build_dir/cjpeg-static" -dct int -quality 85 -progressive -outfile "$build_dir/progressive.jpg" testimages/testorig.ppm
  "$build_dir/djpeg-static" -dct int -outfile "$build_dir/sequential.ppm" "$build_dir/sequential.jpg"
  "$build_dir/djpeg-static" -verbose -dct int -outfile "$build_dir/progressive.ppm" "$build_dir/progressive.jpg"
  cmp "$build_dir/sequential.ppm" "$build_dir/progressive.ppm"
  test "$(sed -n '2p' "$build_dir/progressive.ppm")" = '227 149'
  test "$(wc -c < "$build_dir/progressive.ppm" | tr -d ' ')" = 101484
  echo 'JPEG_BASELINE width=227 height=149 rgb_bytes=101469 sequential=progressive'
}
case "$mode" in
  baseline) baseline ;;
  target)
    test -s fuzz/progressive_replay.cc
    test -s fuzz/progressive_fuzzer.cc
    test -s fuzz/progressive_format.md
    test -s task_tests/progressive_test.cc
    test -s examples/progressive.case
    cmake -S . -B "$build_dir" -DWITH_SIMD=OFF -DWITH_TURBOJPEG=OFF -DENABLE_SHARED=OFF -DENABLE_STATIC=ON -DCMAKE_PROJECT_libjpeg-turbo_INCLUDE="$PWD/task_support/target.cmake"
    cmake --build "$build_dir" --target progressive_replay -j4
    "$build_dir/progressive_replay" --self-test
    "$build_dir/progressive_replay" --replay examples/progressive.case
    mkdir -p "$build_dir/generated"
    "$build_dir/progressive_replay" --generate 71237 8 "$build_dir/generated"
    count=0
    for case_file in "$build_dir/generated"/*; do
      test -f "$case_file"
      "$build_dir/progressive_replay" --replay "$case_file"
      "$build_dir/progressive_replay" --mutate "$case_file" 19217 "$build_dir/mutated.case"
      "$build_dir/progressive_replay" --replay "$build_dir/mutated.case"
      count=$((count+1))
    done
    test "$count" -eq 8
    baseline
    ;;
  *) echo 'usage: bash task_support/run.sh baseline|target' >&2; exit 2 ;;
esac
