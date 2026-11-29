#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
action=${1:-baseline}
[[ $action == baseline || $action == target ]] || exit 2
for mode in seq par; do
 bash task_support/build.sh "$mode"
 args=(--edition=2021 --extern "euc=.build/$mode/libeuc.rlib" -L "dependency=.build/$mode")
 rustc "${args[@]}" task_support/baseline.rs -o .build/$mode/baseline
 .build/$mode/baseline
 if [[ $action == target ]]; then
  test -s checks/fetch_target.rs
  test -s examples/fetch_layers.rs
  rustc "${args[@]}" task_support/runner.rs -o .build/$mode/target
  .build/$mode/target
  rustc "${args[@]}" examples/fetch_layers.rs -o .build/$mode/example
  out=.build/$mode/images
  rm -rf "$out"
  mkdir -p "$out"
  .build/$mode/example "$out"
  for name in coherent noncoherent; do
   file="$out/$name.ppm"
   test -s "$file"
   test "$(head -c 2 "$file")" = P6
   test "$(wc -c < "$file")" -gt 100
  done
  if cmp -s "$out/coherent.ppm" "$out/noncoherent.ppm"; then echo 'missing fetch-mode difference' >&2; exit 1; fi
 fi
done
if [[ $action == target ]]; then
 cmp .build/seq/images/coherent.ppm .build/par/images/coherent.ppm
 cmp .build/seq/images/noncoherent.ppm .build/par/images/noncoherent.ppm
fi
