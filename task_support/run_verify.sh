#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d "${TMPDIR:-/tmp}/task-graphics.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
c++ -O2 -std=c++17 -DCY_NO_INTRIN_H -Wall -Wextra -I. task_support/verify.cpp -o "$out/verify"; "$out/verify"
