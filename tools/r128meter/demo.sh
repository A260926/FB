#!/bin/sh
# Renders the same test program at several sample rates and gains and
# prints the logger's final summary for each.
set -e
cd "$(dirname "$0")"
cargo build --release --offline -q
BIN=${CARGO_TARGET_DIR:-target}/release
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
for rate in 44100 48000 96000 192000; do
    for gain in 0 0.03 6; do
        "$BIN/mkprogram" "$rate" 2 30 "$gain" "$TMP/p.f32"
        printf '%6s Hz  %+5s dB  ' "$rate" "$gain"
        "$BIN/r128meter" "$rate" 2 "$TMP/p.f32" | tail -n 1
    done
done
