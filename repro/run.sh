#!/bin/sh
# Build the static library, then report unpack results/CPU for the sample DNGs
# (or for the files given on the command line).
set -e
cd "$(dirname "$0")/.."
make -f Makefile.dist -j4 lib/libraw.a >/dev/null
c++ -O2 -I. repro/unpack_cost.cpp lib/libraw.a -lz -o repro/unpack_cost
if [ $# -eq 0 ]; then set -- repro/*.dng; fi
repro/unpack_cost "$@"
