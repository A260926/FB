#!/usr/bin/env python3
"""Interleaved A/B benchmark: alternates baseline and optimized binaries so
machine-load drift cancels out. Reports per-binary medians and the speedup
ratio (baseline / optimized)."""
import os
import statistics
import subprocess
import sys
import time

REPO = "/Volumes/UserFBWorkspace/questions/FSEE289F77CE0CU70522R121160F42B1E0/attempts/20261210T162929246454Z/repo"
CORPUS = os.path.join(REPO, "bench_runs", "official_corpus.txt")

BASE = sys.argv[1]
FAST = sys.argv[2]
ROUNDS = int(sys.argv[3]) if len(sys.argv) > 3 else 7


def train(binary, tag, i):
    prefix = os.path.join(REPO, "bench_runs", "ab", f"{tag}_{i}")
    os.makedirs(os.path.dirname(prefix), exist_ok=True)
    for suffix in (".model", ".vocab"):
        try:
            os.remove(prefix + suffix)
        except FileNotFoundError:
            pass
    t0 = time.monotonic()
    proc = subprocess.run(
        [binary, f"--input={CORPUS}", f"--model_prefix={prefix}",
         "--model_type=bpe", "--vocab_size=6000",
         "--character_coverage=0.9995", "--num_threads=1", "--minloglevel=1"],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return time.monotonic() - t0, proc.returncode


base_t, fast_t = [], []
for i in range(ROUNDS):
    # alternate which goes first each round
    order = [(BASE, base_t, "base"), (FAST, fast_t, "fast")] if i % 2 == 0 else \
            [(FAST, fast_t, "fast"), (BASE, base_t, "base")]
    for binary, bucket, tag in order:
        dt, rc = train(binary, tag, i)
        if rc != 0:
            print(f"{tag} run {i} FAILED rc={rc}")
            sys.exit(1)
        bucket.append(dt)
        print(f"{tag:>5} run {i}: {dt:.3f}s", flush=True)

bm, fm = statistics.median(base_t), statistics.median(fast_t)
print(f"\nbase median={bm:.3f}s  fast median={fm:.3f}s")
print(f"speedup = {bm / fm:.3f}x  (target >= 2.6; fast must be <= {bm / 2.6:.3f}s)")
print(f"base runs={[round(x,3) for x in base_t]}")
print(f"fast runs={[round(x,3) for x in fast_t]}")
