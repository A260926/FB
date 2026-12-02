#!/usr/bin/env bash
#
# Run the deterministic drift-compensation loopback tests
# (test/drift_loopback.c + example/sio_loopback.c + src/deterministic.c).
#
# The tests need no sound card: the deterministic backend drives both virtual
# device clocks with exact integer/rational periods and injects signed ppm
# drift, segmented begin/end I/O and one pause/resume.
#
# Usage:
#   test/run_drift_tests.sh [--quick] [--build-dir DIR]
#
# Environment:
#   BUILD_DIR   reuse or choose the CMake build directory
#   CMAKE       cmake executable (default: cmake)
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

QUICK=0
BUILD_DIR="${BUILD_DIR:-}"
while [ $# -gt 0 ]; do
    case "$1" in
        --quick) QUICK=1; shift ;;
        --build-dir) BUILD_DIR="$2"; shift 2 ;;
        -h|--help)
            sed -n '2,16p' "$0"; exit 0 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done

if [ -z "$BUILD_DIR" ]; then
    BUILD_DIR="$(mktemp -d "${TMPDIR:-/tmp}/soundio-drift-build.XXXXXXXX")"
    trap 'rm -rf "$BUILD_DIR"' EXIT
fi

CMAKE_BIN="${CMAKE:-cmake}"

echo "==> Configuring in $BUILD_DIR"
"$CMAKE_BIN" -S "$REPO_ROOT" -B "$BUILD_DIR" \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DCMAKE_BUILD_TYPE=Debug \
    -DENABLE_JACK=OFF -DENABLE_PULSEAUDIO=OFF -DENABLE_ALSA=OFF \
    -DENABLE_COREAUDIO=OFF -DENABLE_WASAPI=OFF

echo "==> Building drift_loopback"
"$CMAKE_BIN" --build "$BUILD_DIR" -j 2 --target drift_loopback

echo "==> Running drift_loopback$([ "$QUICK" -eq 1 ] && echo ' --quick')"
if [ "$QUICK" -eq 1 ]; then
    "$BUILD_DIR/drift_loopback" --quick
else
    "$BUILD_DIR/drift_loopback"
fi
