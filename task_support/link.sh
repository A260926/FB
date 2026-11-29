#!/bin/bash
set -euo pipefail
flags=(-std=c++17 -O1 -pthread -Isrc -Ithird_party/glm -Ithird_party/stb/include -Ithird_party/md5 -I. -include cstring -include cfloat -include src/Render/Software/DistortionSoft.h)
if [[ $(uname -m) == arm64 || $(uname -m) == aarch64 ]]; then flags+=(-DGLM_FORCE_NEON); else flags+=(-mavx2); fi
c++ "${flags[@]}" checks/api_consumer.cpp .task-build/production.a -o .task-build/api-consumer
.task-build/api-consumer
test -s examples/layered_distortion.cpp
c++ "${flags[@]}" examples/layered_distortion.cpp .task-build/production.a -o .task-build/example
rm -f .task-build/layered.ppm
.task-build/example .task-build/layered.ppm
test -s .task-build/layered.ppm
c++ -std=c++17 -O1 task_support/check_ppm.cpp -o .task-build/check-ppm
.task-build/check-ppm .task-build/layered.ppm
c++ "${flags[@]}" task_support/driver.c checks/target.cpp .task-build/production.a -o .task-build/target
