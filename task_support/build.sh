#!/bin/bash
set -euo pipefail
mkdir -p .task-build/objects
sources=(bitstring encparams hash idxgen key mgf ntru poly rand arith sha1 sha2 nist_ctr_drbg rijndael)
if [[ -s src/ctpoly.c ]]; then sources+=(ctpoly); fi
# Only the build products made from this seed may be reused in local guard runs.
# Recompute all source and build-script fingerprints on every invocation.
(cksum task_support/build.sh; find src -type f -print | LC_ALL=C sort | while IFS= read -r name; do cksum "$name"; done) > .task-build/input.now
if ! cmp -s .task-build/input.now .task-build/input.built || [[ ! -s .task-build/libntru.a ]]; then
 rm -f .task-build/libntru.a
 for name in "${sources[@]}"; do
  cc -std=gnu99 -fgnu89-inline -fwrapv -O1 -U__SSSE3__ -U__AVX2__ -I. -Isrc -c "src/$name.c" -o ".task-build/objects/$name.o"
 done
 ar rcs .task-build/libntru.a .task-build/objects/*.o
 cp .task-build/input.now .task-build/input.built
fi
cc -std=gnu99 -fgnu89-inline -fwrapv -O1 -I. -Isrc task_support/baseline.c .task-build/libntru.a -lm -o .task-build/baseline
