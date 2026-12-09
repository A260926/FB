#!/usr/bin/env bash
# Compile the library sources and the CSV demo into build/.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build/classes
javac -nowarn -encoding UTF-8 -d build/classes $(find src/main/java demo -name '*.java')
