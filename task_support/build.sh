#!/usr/bin/env bash
set -euo pipefail
mkdir -p .build
flags=(-std=c++17 -O1 -pthread -I . -I src -I third_party/glm -I third_party/md5 -I third_party/stb/include -I task_support -include cstring -include cstdio)
# Select GLM intrinsics for the host; the renderer keeps its scalar barycentric branch.
case "$(uname -m)" in
 arm64|aarch64) flags+=(-DGLM_FORCE_NEON) ;;
 x86_64|amd64) flags+=(-mavx2) ;;
 *) echo "unsupported CPU" >&2; exit 2 ;;
esac
sources=(src/Render/Software/*.cpp src/Base/Geometry.cpp src/Base/ImageUtils.cpp src/Base/Logger.cpp src/Base/Timer.cpp)
cc -c third_party/md5/md5.c -o .build/md5.o
"${CXX:-c++}" "${flags[@]}" "${sources[@]}" .build/md5.o "$@"
