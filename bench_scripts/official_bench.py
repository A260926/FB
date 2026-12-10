#!/usr/bin/env python3
"""Official-style benchmark: mirrors tools/bench_train.sh timing section.

Usage: official_bench.py <spm_train_binary> <tag> [rounds]
Uses the official corpus (tools/make_corpus.py, 12000 lines, seed 1),
--num_threads=1, character_coverage=0.9995, vocab 6000.
"""
import os
import statistics
import subprocess
import sys
import time

REPO = "/Volumes/UserFBWorkspace/questions/FSEE289F77CE0CU70522R121160F42B1E0/attempts/20261210T162929246454Z/repo"
CORPUS = os.path.join(REPO, "bench_runs", "official_corpus.txt")


def main() -> int:
    binary, tag = sys.argv[1], sys.argv[2]
    rounds = int(sys.argv[3]) if len(sys.argv) > 3 else 5
    out_dir = os.path.join(REPO, "bench_runs", tag)
    os.makedirs(out_dir, exist_ok=True)
    prefix = os.path.join(out_dir, "bpe")
    times = []
    for _ in range(rounds):
        for suffix in (".model", ".vocab"):
            try:
                os.remove(prefix + suffix)
            except FileNotFoundError:
                pass
        t0 = time.monotonic()
        proc = subprocess.run(
            [binary, f"--input={CORPUS}", f"--model_prefix={prefix}",
             "--model_type=bpe", "--vocab_size=6000",
             "--character_coverage=0.9995", "--num_threads=1",
             "--minloglevel=1"],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        dt = time.monotonic() - t0
        if proc.returncode != 0:
            print(f"RUN FAILED rc={proc.returncode}")
            return 1
        times.append(dt)
    med = statistics.median(times)
    runs = " ".join(f"{t:.3f}" for t in times)
    print(f"{tag:>10} official median={med:6.3f}s  runs=[{runs}]")
    return 0


if __name__ == "__main__":
    sys.exit(main())
