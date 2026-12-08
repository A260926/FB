#!/bin/sh
# Build a minimal static libxml2 into build/ and link example/saxpos.
set -e
cd "$(dirname "$0")/.."
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
  -DLIBXML2_WITH_PYTHON=OFF -DLIBXML2_WITH_TESTS=OFF -DLIBXML2_WITH_PROGRAMS=OFF \
  -DLIBXML2_WITH_ICONV=OFF -DLIBXML2_WITH_ZLIB=OFF -DLIBXML2_WITH_LZMA=OFF \
  -DLIBXML2_WITH_HTML=OFF -DLIBXML2_WITH_CATALOG=OFF -DLIBXML2_WITH_SCHEMAS=OFF \
  -DLIBXML2_WITH_RELAXNG=OFF -DLIBXML2_WITH_SCHEMATRON=OFF -DLIBXML2_WITH_XPATH=OFF \
  -DLIBXML2_WITH_XPTR=OFF -DLIBXML2_WITH_XINCLUDE=OFF -DLIBXML2_WITH_C14N=OFF \
  -DLIBXML2_WITH_MODULES=OFF -DLIBXML2_WITH_DEBUG=OFF -DLIBXML2_WITH_THREADS=OFF \
  -DLIBXML2_WITH_READER=OFF -DLIBXML2_WITH_WRITER=OFF -DLIBXML2_WITH_PATTERN=OFF \
  -DLIBXML2_WITH_REGEXPS=OFF -DLIBXML2_WITH_VALID=OFF -DLIBXML2_WITH_OUTPUT=OFF \
  >build-config.log 2>&1 || { cat build-config.log; exit 1; }
cmake --build build -j 8 >build/build.log 2>&1 || { tail -40 build/build.log; exit 1; }
cc -O2 -Wno-deprecated-declarations -Iinclude -Ibuild -Ibuild/include example/saxpos.c build/libxml2.a -lm -o build/saxpos
echo "built build/saxpos"
