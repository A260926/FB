#!/bin/bash
set -euo pipefail
mkdir -p .task-build/plain .task-build/trace
plain_sources=(aes modes eax cmac blockwise gf128 gcm cbcmac ccm ocb chacha20 chacha20poly1305 poly1305)
trace_sources=(aes modes eax cmac blockwise gf128 chacha20 chacha20poly1305 poly1305)
for unit in "${plain_sources[@]}"; do
  clang -std=gnu99 -O0 -g -Isrc -Isrc/ext -c "src/$unit.c" -o ".task-build/plain/$unit.o"
done
for unit in "${trace_sources[@]}"; do
  clang -std=gnu99 -O0 -g -fno-builtin -fsanitize-coverage=trace-pc-guard,trace-stores -Isrc -Isrc/ext -c "src/$unit.c" -o ".task-build/trace/$unit.o"
done
clang -std=gnu99 -O0 -g -Isrc -Isrc/ext .task-build/plain/*.o src/testmodes.c -o .task-build/testmodes
clang -std=gnu99 -O0 -g -Isrc -Isrc/ext .task-build/plain/*.o src/testchacha20poly1305.c -o .task-build/testchacha
clang -std=gnu99 -O0 -g -fno-builtin -Isrc -Isrc/ext .task-build/trace/*.o task_support/count_hooks.c task_support/baseline.c -o .task-build/baseline
