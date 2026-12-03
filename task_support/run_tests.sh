#!/bin/sh
# Offline build + run for the energy-linked vocoder regression tests and
# the usage example.  Same production DSP sources and flags as run.sh;
# everything is generated in-process, no audio devices or external libs.
set -eu
tmp=$(mktemp -d "${TMPDIR:-/tmp}/vdr_tests.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
case "$(uname -s)" in
    Darwin) link_sections=-Wl,-dead_strip ;;
    *) link_sections=-Wl,--gc-sections ;;
esac
src=src/engine/src
lib=$src/audiodsp/lib
dsp=$src/audiodsp/modules
dsp_sources="\
$dsp/filter/vocoder.c $dsp/filter/svf.c $dsp/filter/svf_stereo.c \
$dsp/modulation/env_follower2.c $lib/amp.c $lib/denormal.c \
$lib/interpolate-linear.c $lib/pitch_core.c $lib/smoother-linear.c \
$lib/lmalloc.c $lib/math.c $src/compiler.c $src/log.c"
common_flags="-std=c11 -O2 -Wall -Wextra -D_GNU_SOURCE -DCACHE_LINE_SIZE=64 \
    -ffunction-sections -fdata-sections -I src/engine/include \
    -I task_support/vendor/libsndfile"

# shellcheck disable=SC2086
${CC:-cc} $common_flags task_support/test_energy_vocoder.c $dsp_sources \
    $link_sections -lm -pthread -o "$tmp/test_energy_vocoder"
# shellcheck disable=SC2086
${CC:-cc} $common_flags task_support/example_energy_mode.c $dsp_sources \
    $link_sections -lm -pthread -o "$tmp/example_energy_mode"

"$tmp/test_energy_vocoder"
"$tmp/example_energy_mode"
