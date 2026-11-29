#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-baseline}
bash task_support/cases.sh "$mode"
if [[ $mode == target ]]; then
  test -s src/zimg/video/tonemap.cpp
  c++ -std=c++17 -O1 -Isrc/zimg task_support/api_probe.cpp .task-build/libzimg.a -pthread -o .task-build/api_probe
  .task-build/api_probe
  test -s doc/example/video_tonemap.cpp
  c++ -std=c++17 -O1 -Isrc/zimg doc/example/video_tonemap.cpp .task-build/libzimg.a -pthread -o .task-build/demo
  rm -f .task-build/video_sdr.ppm
  .task-build/demo > .task-build/demo.log
  cat .task-build/demo.log
  grep -Fx 'VIDEO_TONEMAP_DEMO frames=4' .task-build/demo.log
  test -s .task-build/video_sdr.ppm
fi
