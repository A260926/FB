#!/usr/bin/env python3
"""CPU-time benchmark: measures consumed CPU (user+sys) via getrusage rather
than wall time, so contention with other processes does not inflate results.
Also reports child peak RSS. Interleaves baseline and optimized binaries."""
import os
import resource
import statistics
import subprocess
import sys

REPO = "/Volumes/UserFBWorkspace/questions/FSEE289F77CE0CU70522R121160F42B1E0/attempts/20261210T162929246454Z/repo"
CORPUS = os.path.join(REPO, "bench_runs", "official_corpus.txt")

BASE = sys.argv[1]
FAST = sys.argv[2]
ROUNDS = int(sys.argv[3]) if len(sys.argv) > 3 else 7


def child_cpu():
    r = resource.getrusage(resource.RUSAGE_CHILDREN)
    return r.ru_utime + r.ru_stime, r.ru_maxrss


def train(binary, tag, i):
    prefix = os.path.join(REPO, "bench_runs", "ab", f"cpu_{tag}_{i}")
    os.makedirs(os.path.dirname(prefix), exist_ok=True)
    for suffix in (".model", ".vocab"):
        try:
            os.remove(prefix + suffix)
        except FileNotFoundError:
            pass
    c0, _ = child_cpu()
    proc = subprocess.run(
        [binary, f"--input={CORPUS}", f"--model_prefix={prefix}",
         "--model_type=bpe", "--vocab_size=6000",
         "--character_coverage=0.9995", "--num_threads=1", "--minloglevel=1"],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    c1, rss = child_cpu()
    return c1 - c0, rss, proc.returncode


base_c, fast_c, base_rss, fast_rss = [], [], [], []
for i in range(ROUNDS):
    order = [(BASE, base_c, base_rss, "base"), (FAST, fast_c, fast_rss, "fast")] \
        if i % 2 == 0 else \
        [(FAST, fast_c, fast_rss, "fast"), (BASE, base_c, base_rss, "base")]
    for binary, bucket, rss_bucket, tag in order:
        cpu, rss, rc = train(binary, tag, i)
        if rc != 0:
            print(f"{tag} run {i} FAILED rc={rc}")
            sys.exit(1)
        bucket.append(cpu)
        rss_bucket.append(rss)
        print(f"{tag:>5} run {i}: cpu={cpu:.3f}s rss={rss}KB", flush=True)

bm, fm = statistics.median(base_c), statistics.median(fast_c)
print(f"\nbase cpu median={bm:.3f}s  fast cpu median={fm:.3f}s")
print(f"CPU speedup = {bm / fm:.3f}x  (target >= 2.6)")
print(f"base peak rss median={statistics.median(base_rss)}KB")
print(f"fast peak rss median={statistics.median(fast_rss)}KB")
print(f"base cpu runs={[round(x,3) for x in base_c]}")
print(f"fast cpu runs={[round(x,3) for x in fast_c]}")
