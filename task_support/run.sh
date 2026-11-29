#!/bin/sh
set -eu
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
case "$(uname -s)" in
    Darwin) link_sections=-Wl,-dead_strip ;;
    *) link_sections=-Wl,--gc-sections ;;
esac
src=src/engine/src
lib=$src/audiodsp/lib
dsp=$src/audiodsp/modules
"${CC:-cc}" -std=c11 -O2 -D_GNU_SOURCE -DCACHE_LINE_SIZE=64 \
    -ffunction-sections -fdata-sections -I src/engine/include \
    -I task_support/vendor/libsndfile task_support/observe.c \
    "$dsp/filter/vocoder.c" "$dsp/filter/svf.c" "$dsp/filter/svf_stereo.c" \
    "$dsp/modulation/env_follower2.c" "$lib/amp.c" "$lib/denormal.c" \
    "$lib/interpolate-linear.c" "$lib/pitch_core.c" "$lib/smoother-linear.c" \
    "$lib/lmalloc.c" "$lib/math.c" "$src/compiler.c" "$src/log.c" \
    "$link_sections" -lm -pthread -o "$tmp/observe"
"$tmp/observe"
