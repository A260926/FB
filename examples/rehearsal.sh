#!/bin/bash
set -euo pipefail
root="$(cd -- "$(dirname -- "$0")/.." && pwd)"
build="$(mktemp -d)"
trap 'rm -rf -- "$build"' EXIT
bash "$root/examples/build-rehearsal.sh" "$root" "$build" "$root/examples/rehearsal.c"
printf 'geometry differences; cumulative solve CPU seconds\n'
"$build/rehearsal" "$root/examples/limbs.txt" 150000
