#!/bin/sh
set -eu
scratch=$(mktemp -d "${TMPDIR:-/tmp}/media-example.XXXXXXXX")
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
mkdir -p "$scratch/include" && cat h/base.h h/pitchamdf.h > "$scratch/include/soundpipe.h" && cc -DSPFLOAT=float -DNO_LIBSNDFILE -I"$scratch/include" example/pitch.c modules/base.c modules/pitchamdf.c -lm -o "$scratch/pitch" && "$scratch/pitch"
