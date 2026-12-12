#!/bin/bash
set -eu
cd "$(dirname "$0")"
export RUSTUP_TOOLCHAIN=stable
export CARGO_BUILD_JOBS=2
build="$(mktemp -d)"
trap 'rm -rf "$build"' EXIT
python3 -B rss_limit.py --rss-mb 2048 --timeout 59 -- cargo build --locked --offline --no-default-features --features std,simd --release --example tile_preview --target-dir "$build"
python3 -B rss_limit.py --rss-mb 200 --timeout 12 -- "$build/release/examples/tile_preview"
