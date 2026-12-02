#!/bin/sh
set -eu
scratch=$(mktemp -d "${TMPDIR:-/tmp}/pitchtrack-example.XXXXXXXX")
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
mkdir -p "$scratch/include" && cat h/base.h h/pitchamdf.h h/pitchtrack.h > "$scratch/include/soundpipe.h" && cc -DSPFLOAT=float -DNO_LIBSNDFILE -I"$scratch/include" example/pitchtrack.c modules/base.c modules/pitchamdf.c modules/pitchtrack.c -lm -o "$scratch/pitchtrack" && "$scratch/pitchtrack"
