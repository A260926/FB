#!/usr/bin/env bash
# Build the nanobind extension in place (no pip / scikit-build needed).
# Result: src/sparse_dot_topn/lib/_sparse_dot_topn_core<EXT_SUFFIX>
# Usage: tools/build_inplace.sh            (from the repository root)
#        PYTHON=python3.13 CXX=clang++ tools/build_inplace.sh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PYTHON="${PYTHON:-python3}"
CXX="${CXX:-c++}"
PY_INC="$("$PYTHON" -c 'import sysconfig; print(sysconfig.get_paths()["include"])')"
EXT="$("$PYTHON" -c 'import sysconfig; print(sysconfig.get_config_var("EXT_SUFFIX"))')"
NB="$ROOT/third_party/nanobind"
OUT="$ROOT/src/sparse_dot_topn/lib/_sparse_dot_topn_core$EXT"
BUILD="$ROOT/build/inplace"
mkdir -p "$BUILD"
CXXFLAGS=(-std=c++17 -O3 -DNDEBUG -fPIC -fvisibility=hidden -fno-strict-aliasing
          -I"$NB/include" -I"$NB/ext/robin_map/include" -I"$ROOT/src/sparse_dot_topn_core/include" -I"$PY_INC")
LDFLAGS=(-shared)
case "$(uname -s)" in
  Darwin) LDFLAGS+=(-undefined dynamic_lookup) ;;
esac
# nanobind runtime only depends on its own sources; rebuild it only when missing.
NB_OBJ="$BUILD/nb_combined.o"
if [[ ! -f "$NB_OBJ" || "$NB/src/nb_combined.cpp" -nt "$NB_OBJ" ]]; then
  "$CXX" "${CXXFLAGS[@]}" -c "$NB/src/nb_combined.cpp" -o "$NB_OBJ" &
  PIDS=($!)
else
  PIDS=()
fi
OBJS=()
for f in "$ROOT"/src/sparse_dot_topn_core/src/*.cpp; do
  o="$BUILD/$(basename "${f%.cpp}").o"
  "$CXX" "${CXXFLAGS[@]}" -c "$f" -o "$o" &
  OBJS+=("$o")
  PIDS+=($!)
done
for p in "${PIDS[@]}"; do wait "$p"; done
"$CXX" "${LDFLAGS[@]}" "$NB_OBJ" "${OBJS[@]}" -o "$OUT"
echo "built $OUT"
