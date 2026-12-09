#!/usr/bin/env bash
# Run Kendall's test on the sample CSV files under demo/data (or files given as arguments).
set -euo pipefail
cd "$(dirname "$0")"
./build.sh
if [ $# -eq 0 ]; then set -- demo/data/*.csv; fi
java -cp build/classes KendallCsv "$@"
