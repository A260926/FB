#!/usr/bin/env python3
"""CPU-time benchmark over all (corpus, vocab) combinations. Uses consumed
child CPU (user+sys), immune to scheduling contention. Interleaves binaries."""
import os
import resource
import statistics
import subprocess
import sys

REPO = "/Volumes/UserFBWorkspace/questions/FSEE289F77CE0CU70522R121160F42B1E0/attempts/20261210T162929246454Z/repo"
BENCH = os.path.join(os.environ["TMPDIR"], "spmbench")

CASES = [
    ("official", os.path.join(REPO, "bench_runs", "official_corpus.txt"), "6000",
     ["--character_coverage=0.9995"]),
    ("c1_mix", os.path.join(BENCH, "corpus1_mix.txt"), "6000", []),
    ("c2_cjk_long", os.path.join(BENCH, "corpus2_cjk_long.txt"), "6000", []),
    ("c3_latcyr", os.path.join(BENCH, "corpus3_latcyr.txt"), "5000", []),
]

BASE, FAST = sys.argv[1], sys.argv[2]
ROUNDS = int(sys.argv[3]) if len(sys.argv) > 3 else 4


def child_cpu():
    r = resource.getrusage(resource.RUSAGE_CHILDREN)
    return r.ru_utime + r.ru_stime


def train(binary, corpus, vsize, extra, out_prefix):
    os.makedirs(os.path.dirname(out_prefix), exist_ok=True)
    for sfx in (".model", ".vocab"):
        try:
            os.remove(out_prefix + sfx)
        except FileNotFoundError:
            pass
    c0 = child_cpu()
    rc = subprocess.run(
        [binary, f"--input={corpus}", f"--model_prefix={out_prefix}",
         "--model_type=bpe", f"--vocab_size={vsize}", "--num_threads=1",
         "--minloglevel=1"] + extra,
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode
    return child_cpu() - c0, rc


for name, corpus, vsize, extra in CASES:
    bt, ft = [], []
    for i in range(ROUNDS):
        order = [(BASE, bt, "b"), (FAST, ft, "f")] if i % 2 == 0 \
            else [(FAST, ft, "f"), (BASE, bt, "b")]
        for binary, bucket, tag in order:
            cpu, rc = train(binary, corpus, vsize, extra,
                            os.path.join(REPO, "bench_runs", "ab",
                                         f"{name}_{tag}_{i}"))
            if rc != 0:
                print(f"{name} {tag} FAILED rc={rc}")
                sys.exit(1)
            bucket.append(cpu)
    bm, fm = statistics.median(bt), statistics.median(ft)
    print(f"{name:>12} v{vsize}: base={bm:6.3f}s fast={fm:6.3f}s "
          f"speedup={bm/fm:5.2f}x")
