#!/usr/bin/env bash
set -euo pipefail
mode=${1:?seq or par}
mkdir -p .build/$mode
rustc --edition=2021 --crate-name clipline --crate-type rlib --cfg 'feature="func"' --cfg 'feature="iter"' vendor/clipline/src/lib.rs -o .build/$mode/libclipline.rlib
build_euc() {
 rustc --edition=2021 --crate-name euc --crate-type rlib src/lib.rs --extern clipline=.build/$mode/libclipline.rlib -L dependency=.build/$mode "$@" -o .build/$mode/libeuc.rlib
}
if [[ $mode == par ]]; then build_euc --cfg 'feature="par"'; else build_euc; fi
