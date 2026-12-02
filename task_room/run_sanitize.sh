#!/usr/bin/env bash
# Sanitizer build/run of the headless room tests (development aid).
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$REPO_ROOT"
OUT="$SCRIPT_DIR/build/test_room_san"
mkdir -p "$SCRIPT_DIR/build"
c++ -std=c++11 -O1 -g -Wall -Wextra -fsanitize=address,undefined \
    -fno-omit-frame-pointer -I NHHall \
    task_room/test_room.cpp -o "$OUT"
"$OUT"
echo "SANITIZER_TESTS_OK"
