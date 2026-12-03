set -eu
# 无窗口自动曝光演示，不依赖 Win32 平台层（通过 MINI3D_CORE_ONLY 编入核心）。
# 若系统 mktemp 受限，可以显式给出构建目录：BUILD_DIR=/path sh exposure_demo.sh
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
if [ "${BUILD_DIR:-}" != "" ]; then
    build=$BUILD_DIR
else
    build=$(mktemp -d)
fi
mkdir -p "$build"
"${CC:-cc}" -std=c99 -O2 "$root/task_support/exposure_demo.c" -lm -o "$build/demo"
"$build/demo" "${1:-$root/exposure_demo.ppm}"
