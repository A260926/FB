#!/bin/sh
set -eu
scratch=$(mktemp -d "${TMPDIR:-/tmp}/wave-plan.XXXXXXXX")
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
cc -std=gnu99 -Wall -Wextra -Ilibdcadec \
    example/wave_plan.c libdcadec/dca_waveout.c libdcadec/ta.c \
    -o "$scratch/wave_plan" && "$scratch/wave_plan" "$scratch"
