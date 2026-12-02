#!/usr/bin/env bash
# =============================================================================
# run_tests.sh -- build and run the sound-card-free verification for the
# NHHall rectangular room mode.
#
#   1. C++ behavior tests (geometry oracle, validation, transition weights,
#      integrated move-listener continuity, mode-off regression)
#   2. chugin registration smoke test (dlopen NHHall.chug + ck_query stubs)
#   3. the original task_baseline probe
#
# No audio device and no Chuck installation are required for steps 1-3.
# If `chuck` is on PATH, the headless ChucK script is additionally run in NRT
# mode (best effort).
# =============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$REPO_ROOT"

BUILD_DIR="$SCRIPT_DIR/build"
mkdir -p "$BUILD_DIR/traces"

CXX="${CXX:-c++}"
CXXFLAGS_STD="-std=c++11 -O2 -Wall -Wextra"

echo "== [1/4] building C++ room behavior tests =="
$CXX $CXXFLAGS_STD -I NHHall \
    task_room/test_room.cpp \
    -o "$BUILD_DIR/test_room"

echo "== [2/4] running C++ room behavior tests =="
"$BUILD_DIR/test_room"

echo
echo "== [3/4] building NHHall.chug =="
$CXX $CXXFLAGS_STD -fPIC -I chuck/include \
    -c NHHall/NHHall.cpp -o "$BUILD_DIR/NHHall.o"
$CXX -O2 -shared -fPIC "$BUILD_DIR/NHHall.o" -o "$BUILD_DIR/NHHall.chug"
echo "built $BUILD_DIR/NHHall.chug"

echo
echo "== [4/4] chugin query registration smoke test =="
DL_LIB=""
case "$(uname -s)" in
    Linux) DL_LIB="-ldl" ;;
    Darwin) DL_LIB="" ;;  # dlopen is in libSystem on macOS
    *) DL_LIB="-ldl" ;;
esac
$CXX $CXXFLAGS_STD -I chuck/include \
    task_room/test_chugin_query.cpp $DL_LIB \
    -o "$BUILD_DIR/test_chugin_query"
"$BUILD_DIR/test_chugin_query" "$BUILD_DIR/NHHall.chug"

echo
echo "== baseline probe (original NHHall) =="
bash task_baseline/baseline.sh

if command -v chuck >/dev/null 2>&1; then
    echo
    echo "== optional: headless ChucK room script (chuck found) =="
    chuck --nrt --chugin:"$BUILD_DIR/NHHall.chug" \
        task_room/room_headless.ck || {
            echo "NOTE: headless chuck run reported an error (see above)"; }
else
    echo
    echo "chuck not found on PATH; skipping ChucK script execution."
    echo "The ChucK usage example is NHHall/nhhall-room.ck and the headless"
    echo "check is task_room/room_headless.ck (run with:"
    echo "  chuck --nrt --chugin:$BUILD_DIR/NHHall.chug task_room/room_headless.ck)."
fi

echo
echo "ALL_ROOM_TESTS_DONE"
