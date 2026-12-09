#!/usr/bin/env bash
# Build pycrfsuite._pycrfsuite in place without pip/setuptools.
# Needs a C/C++ compiler and Cython importable from $PYTHON (default: python3).
set -euo pipefail
cd "$(dirname "$0")"
PY="${PYTHON:-python3}"
CC="${CC:-cc}"
CXX="${CXX:-c++}"
JOBS="${JOBS:-4}"
OPT="${OPT:--O2}"
INC="$("$PY" -c 'import sysconfig; print(sysconfig.get_paths()["include"])')"
EXT="$("$PY" -c 'import sysconfig; print(sysconfig.get_config_var("EXT_SUFFIX"))')"
case "$(uname -s)" in
  Darwin) LDFLAGS="-undefined dynamic_lookup" ;;
  *) LDFLAGS="" ;;
esac
OBJ=build/obj
rm -rf "$OBJ" pycrfsuite/_pycrfsuite*.so
mkdir -p "$OBJ"

"$PY" -m cython -3 --cplus -I pycrfsuite pycrfsuite/_pycrfsuite.pyx -o build/_pycrfsuite.cpp

INCS="-Icrfsuite/include -Icrfsuite/lib/cqdb/include -Iliblbfgs/include -Ipycrfsuite -I$INC"
csrcs=(crfsuite/lib/crf/src/*.c crfsuite/lib/cqdb/src/cqdb.c crfsuite/lib/cqdb/src/lookup3.c liblbfgs/lib/*.c)
cxxsrcs=(build/_pycrfsuite.cpp pycrfsuite/trainer_wrapper.cpp crfsuite/swig/crfsuite.cpp)

compile() {
  local src="$1" out="$OBJ/$(echo "$1" | tr '/' '_').o"
  case "$src" in
    *.c) $CC $OPT -fPIC -std=c99 -D_POSIX_C_SOURCE=200112L -w $INCS -c "$src" -o "$out" ;;
    *) $CXX $OPT -fPIC -std=c++11 -w $INCS -c "$src" -o "$out" ;;
  esac
}
export -f compile
export OBJ INCS CC CXX OPT
printf '%s\n' "${csrcs[@]}" "${cxxsrcs[@]}" | xargs -P "$JOBS" -I{} bash -c 'compile "$@"' _ {}

$CXX -shared -fPIC $LDFLAGS "$OBJ"/*.o -o "pycrfsuite/_pycrfsuite$EXT"
echo "built pycrfsuite/_pycrfsuite$EXT"
