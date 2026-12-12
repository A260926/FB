#!/bin/sh
set -eu
build=$1
rustc -O --crate-name plotters_backend --crate-type rlib --edition 2018 plotters-backend/src/lib.rs -o "$build/libplotters_backend.rlib"
rustc -O --crate-name plotters_svg --crate-type rlib --edition 2018 plotters-svg/src/lib.rs --extern plotters_backend="$build/libplotters_backend.rlib" -o "$build/libplotters_svg.rlib"
