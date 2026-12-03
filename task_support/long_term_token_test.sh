#!/bin/sh
set -eu
scratch=$(mktemp -d "${TMPDIR:-/tmp}/lt-token.XXXXXXXX")
trap 'rm -rf "$scratch"' EXIT HUP INT TERM
cc -std=gnu11 -Wall -Wextra -Werror $(if [ "$(uname -s):$(uname -m)" = Darwin:arm64 ]; then echo "-U__aarch64__ -U__ARM_NEON"; fi) example/long_term_token_test.c -o "$scratch/long_term_token_test"
"$scratch/long_term_token_test"
