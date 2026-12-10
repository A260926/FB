#!/usr/bin/env python3
"""Benchmark driver: runs spm_train over fixed (corpus, vocab_size) combos.

Usage: bench.py <spm_train_binary> <tag> <out_dir> [rounds]
Writes per-run timings and prints median wall times. Single-threaded trainer,
so timings reflect single-core performance.
"""
import os
import statistics
import subprocess
import sys
import time

BENCH = os.path.join(os.environ["TMPDIR"], "spmbench")

CASES = [
    ("corpus1_mix.txt", 6000),
    ("corpus2_cjk_long.txt", 6000),
    ("corpus3_latcyr.txt", 5000),
]


def main() -> int:
    binary, tag, out_dir = sys.argv[1], sys.argv[2], sys.argv[3]
    rounds = int(sys.argv[4]) if len(sys.argv) > 4 else 5
    os.makedirs(out_dir, exist_ok=True)
    print(f"== {tag} ({binary}) ==", flush=True)
    for corpus_name, vocab_size in CASES:
        corpus = os.path.join(BENCH, corpus_name)
        prefix = os.path.join(out_dir, f"{tag}_{corpus_name[:-4]}_v{vocab_size}")
        times = []
        for _ in range(rounds):
            for suffix in (".model", ".vocab"):
                try:
                    os.remove(prefix + suffix)
                except FileNotFoundError:
                    pass
            t0 = time.monotonic()
            proc = subprocess.run(
                [binary, f"--input={corpus}", f"--model_prefix={prefix}",
                 "--model_type=bpe", f"--vocab_size={vocab_size}"],
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            dt = time.monotonic() - t0
            if proc.returncode != 0:
                print(f"RUN FAILED: {corpus_name} vsize={vocab_size} rc={proc.returncode}")
                return 1
            times.append(dt)
        med = statistics.median(times)
        runs = " ".join(f"{t:.3f}" for t in times)
        print(f"{corpus_name:>24} v{vocab_size:<6} median={med:6.3f}s  runs=[{runs}]",
              flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
