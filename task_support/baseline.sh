#!/bin/sh
set -eu
scratch=$(mktemp -d "${TMPDIR:-/tmp}/media-example.XXXXXXXX")
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
cc -std=gnu99 -Ilibdcadec example/wave.c libdcadec/dca_waveout.c libdcadec/ta.c -o "$scratch/wave" && "$scratch/wave" "$scratch/ambient.wav"
