#!/usr/bin/env bash
set -euo pipefail
out=$(mktemp -d "${TMPDIR:-/tmp}/task-audio.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
cmake -S . -B "$out" -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DENABLE_JACK=OFF -DENABLE_PULSEAUDIO=OFF -DENABLE_ALSA=OFF -DENABLE_COREAUDIO=OFF -DENABLE_WASAPI=OFF
cmake --build "$out" -j 2
"$out/unit_tests" 'ring buffer basic'
"$out/unit_tests" 'create output stream'
printf '%s'\\n BASELINE_OK
