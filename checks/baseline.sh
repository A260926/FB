#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash checks/build.sh
./build/test/test -C
