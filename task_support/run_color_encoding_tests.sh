#!/bin/sh
# Build and run the GLM_GTX_color_encoding_config tests. The matrix-vector work
# in the test walks a flat column-major array in shader evaluation order, so no
# graphics device is required.
set -eu
scratch=$(mktemp -d "${TMPDIR:-/tmp}/color-encoding-test.XXXXXXXX")
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
c++ -std=c++17 -I. -Wall -Wextra -Wpedantic -Werror \
	test/gtx/gtx_color_encoding_config.cpp -o "$scratch/color_encoding_test" \
	&& "$scratch/color_encoding_test"
