#!/bin/sh
# Build libADLMIDI (DosBox only, no MIDI sequencer) and run the deterministic
# OPL3 register-stream capture / offline-render exercise.
set -eu
build=$(mktemp -d "${TMPDIR:-/tmp}/audio-adlmidi-capture.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
root=$(cd "$(dirname "$0")/.." && pwd)
cmake -S "$root" -B "$build" \
    -DWITH_MIDI_SEQUENCER=OFF \
    -DUSE_NUKED_EMULATOR=OFF \
    -DUSE_OPAL_EMULATOR=OFF \
    -DUSE_JAVA_EMULATOR=OFF \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build "$build" --target ADLMIDI_static --parallel 2

"${CC:-cc}" -I"$root/include" -c "$root/task_support/capture_test.c" -o "$build/capture_test.o"
archive=$(find "$build" -name 'libADLMIDI.a' -print -quit)
test -n "$archive"
"${CXX:-c++}" "$build/capture_test.o" "$archive" -lm -o "$build/capture_test"

out="$build/capout"
mkdir -p "$out"
"$build/capture_test" "$out"
