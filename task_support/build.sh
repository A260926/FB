#!/bin/bash
set -euo pipefail
bits=${1:?32 or 64}
purpose=${2:-baseline}
[[ $bits == 32 || $bits == 64 ]]
flags="-DMP_${bits}BIT"
if [[ $purpose == target ]]; then flags+=" -DLTM_CT_AUDIT"; fi
cmake -S . -B .task-build/$bits -DBUILD_TESTING=OFF -DBUILD_SHARED_LIBS=OFF -DCMAKE_C_FLAGS="$flags"
cmake --build .task-build/$bits -j2
