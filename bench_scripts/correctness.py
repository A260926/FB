#!/usr/bin/env python3
"""Correctness check: train with a given binary and diff every vocab against
the saved baseline references. Exits non-zero on any difference."""
import os
import subprocess
import sys

REPO = "/Volumes/UserFBWorkspace/questions/FSEE289F77CE0CU70522R121160F42B1E0/attempts/20261210T162929246454Z/repo"
BENCH = os.path.join(os.environ["TMPDIR"], "spmbench")
OUT = os.path.join(REPO, "bench_runs", "fast_check")
os.makedirs(OUT, exist_ok=True)

binary = sys.argv[1]

# (corpus, ref_vocab, extra args)
CASES = [
    (os.path.join(REPO, "bench_runs", "official_corpus.txt"),
     os.path.join(REPO, "bench_runs", "ref_official", "bpe.vocab"),
     ["--character_coverage=0.9995", "--num_threads=1", "--minloglevel=1"], "official"),
    (os.path.join(BENCH, "corpus1_mix.txt"),
     os.path.join(BENCH, "ref", "c1.vocab"), [], "c1"),
    (os.path.join(BENCH, "corpus2_cjk_long.txt"),
     os.path.join(BENCH, "ref", "c2.vocab"), [], "c2"),
    (os.path.join(BENCH, "corpus3_latcyr.txt"),
     os.path.join(BENCH, "ref", "c3.vocab"), [], "c3"),
]

VSIZE = {"official": "6000", "c1": "6000", "c2": "6000", "c3": "5000"}
ok = True
for corpus, ref, extra, tag in CASES:
    prefix = os.path.join(OUT, tag)
    for suffix in (".model", ".vocab"):
        try:
            os.remove(prefix + suffix)
        except FileNotFoundError:
            pass
    proc = subprocess.run(
        [binary, f"--input={corpus}", f"--model_prefix={prefix}",
         "--model_type=bpe", f"--vocab_size={VSIZE[tag]}"] + extra,
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if proc.returncode != 0:
        print(f"{tag}: TRAIN FAILED rc={proc.returncode}")
        ok = False
        continue
    with open(ref, encoding="utf-8") as f:
        ref_lines = f.readlines()
    with open(prefix + ".vocab", encoding="utf-8") as f:
        new_lines = f.readlines()
    if ref_lines == new_lines:
        print(f"{tag:>9}: IDENTICAL ({len(new_lines)} lines)")
    else:
        ok = False
        n = min(len(ref_lines), len(new_lines))
        first = next((i for i in range(n) if ref_lines[i] != new_lines[i]), n)
        print(f"{tag:>9}: DIFFER first mismatch at line {first} "
              f"ref={ref_lines[first].strip()!r} new={new_lines[first].strip()!r}")

sys.exit(0 if ok else 1)
