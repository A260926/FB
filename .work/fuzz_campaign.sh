#!/bin/bash
# Background ASan/UBSan mutation campaign against the hardened decoder.
W=/Volumes/UserFBWorkspace/questions/FS0C0AC9D4D9B1U70528R121119EB6B2A0/attempts/20261210T162846899161Z/repo/.work
export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1
echo "=== campaign start $(date) ==="
"$W/qfuzz_asan" 4000000 "$W/corpus/good/gradient.qoi"
echo "gradient-seed rc=$?"
"$W/qfuzz_asan" 4000000 "$W/corpus/bad/upload_cut.qoi"
echo "cut-seed rc=$?"
"$W/qfuzz_asan" 4000000 "$W/corpus/good/g_noise_37x53_rgba.qoi"
echo "noise-seed rc=$?"
echo "=== campaign done $(date) ==="
