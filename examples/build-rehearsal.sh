#!/bin/bash
set -euo pipefail
root="$1"
build="$2"
driver="$3"
cmake -S "$root" -B "$build" -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DUNAME_PROGRAM="$root/examples/host-uname.sh" -DCMAKE_BUILD_TYPE=Release >&2
cmake --build "$build" -j2 >&2
cc -O3 -std=c11 -I"$root/ik/include/public" -I"$build/ik/include/public" "$driver" "$build/ik/ik.a" -lm -o "$build/rehearsal"
