#!/usr/bin/env bash
# 原地编译 C++ 扩展 hmmlearn._hmmc（源码树没有 .git，版本号用固定值）。
# 依赖：numpy、scipy、scikit-learn、pybind11、setuptools。
set -euo pipefail
cd "$(dirname "$0")"
PY="${PYTHON:-python3}"
SETUPTOOLS_SCM_PRETEND_VERSION=0.3.3 "$PY" setup.py -q build_ext --inplace --build-lib src >/dev/null
ls src/hmmlearn/_hmmc*.so >/dev/null
