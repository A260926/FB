#!/bin/bash
# Configure, build and run the SpinningRing problem, then summarise the
# conservation diagnostics written by the analysis output.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
IDEFIX_DIR="${IDEFIX_DIR:-$(cd "$HERE/../../.." && pwd)}"
INI="${1:-$HERE/idefix.ini}"
INI="$(cd "$(dirname "$INI")" && pwd)/$(basename "$INI")"
BUILD="${BUILD_DIR:-$PWD/build-spinningring}"
mkdir -p "$BUILD"
cd "$BUILD"
if [ ! -f Makefile ]; then
  cmake "$IDEFIX_DIR" -DIdefix_PROBLEM_DIR="$HERE" -DKokkos_ENABLE_SERIAL=ON \
        -DCMAKE_BUILD_TYPE=Release > cmake.log
fi
make -j"${JOBS:-4}" > make.log
RUN="$BUILD/run"
rm -rf "$RUN" && mkdir -p "$RUN" && cd "$RUN"
"$BUILD/idefix" -i "$INI" -nolog > idefix.log
grep -E "Completed" idefix.log
awk 'NR==1{m0=$2;l0=$3;e0=$4}
     {dm=($2-m0)/m0; dl=($3-l0)/l0; de=($4-e0)/e0;
      if(dm<0)dm=-dm; if(dl<0)dl=-dl; if(de<0)de=-de;
      if(dm>mm)mm=dm; if(dl>ml)ml=dl; if(de>me)me=de}
     END{printf "max relative drift: mass %.3e  Lz %.3e  Etot %.3e\n", mm, ml, me}' conservation.dat
