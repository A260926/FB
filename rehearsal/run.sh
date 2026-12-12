#!/usr/bin/env bash
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cmake -S "$root" -B "$out" -DCMAKE_BUILD_TYPE=Release \
  -DlibADLMIDI_STATIC=ON -DlibADLMIDI_SHARED=OFF -DWITH_EMBEDDED_BANKS=OFF \
  -DWITH_MIDI_SEQUENCER=OFF -DUSE_DOSBOX_EMULATOR=ON -DUSE_NUKED_EMULATOR=OFF \
  -DUSE_OPAL_EMULATOR=OFF -DUSE_JAVA_EMULATOR=OFF -DUSE_ESFMU_EMULATOR=OFF \
  -DUSE_MAME_EMULATOR=OFF -DUSE_YMFM_EMULATOR=OFF >/dev/null
cmake --build "$out" -j1 --target ADLMIDI_static >/dev/null
lib=$(find "$out" -name libADLMIDI.a -print -quit)
c++ -std=c++17 -O2 -I "$root/include" -I "$root/src/wopl" "$root/rehearsal/preview.cpp" "$lib" -o "$out/preview"
"$out/preview" "$out/rehearsal.wopl"
