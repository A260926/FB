#!/bin/sh
set -eu
build=$(mktemp -d "${TMPDIR:-/tmp}/audio-adlmidi.XXXXXXXX")
trap 'rm -rf "$build"' EXIT
cmake -S . -B "$build" -DWITH_MIDI_SEQUENCER=OFF -DUSE_NUKED_EMULATOR=OFF -DUSE_OPAL_EMULATOR=OFF -DUSE_JAVA_EMULATOR=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build "$build" --target ADLMIDI_static --parallel 2
"${CC:-cc}" -Iinclude -c task_support/baseline.c -o "$build/baseline.o"
archive=$(find "$build" -name 'libADLMIDI.a' -print -quit)
test -n "$archive"
"${CXX:-c++}" "$build/baseline.o" "$archive" -lm -o "$build/baseline"
"$build/baseline"
