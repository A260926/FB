#!/usr/bin/env python3
"""Make a synthetic reference and a fragmented scaffold that is stitched together
from many short pieces of that reference (both strands, ~0.4% divergence,
short random spacers between pieces).

usage: make_scaffold.py OUTDIR N_PIECES [REF_LEN]
"""
import os, random, sys

def main():
    out = sys.argv[1]
    n_piece = int(sys.argv[2])
    ref_len = int(sys.argv[3]) if len(sys.argv) > 3 else 3000000
    rng = random.Random(42)
    os.makedirs(out, exist_ok=True)
    ref = "".join(rng.choices("ACGT", k=ref_len))
    comp = str.maketrans("ACGT", "TGCA")
    with open(os.path.join(out, "ref.fa"), "w") as f:
        f.write(">ref\n")
        for i in range(0, ref_len, 80):
            f.write(ref[i:i+80] + "\n")
    parts = []
    for _ in range(n_piece):
        L = rng.randint(100, 180)
        p = rng.randint(0, ref_len - L)
        s = ref[p:p+L]
        if rng.random() < 0.5:
            s = s[::-1].translate(comp)
        s = "".join(c if rng.random() >= 0.004 else rng.choice("ACGT") for c in s)
        parts.append(s)
        parts.append("".join(rng.choices("ACGT", k=rng.randint(20, 60))))
    seq = "".join(parts)
    with open(os.path.join(out, "scaffold.fa"), "w") as f:
        f.write(">scaffold_%d\n" % n_piece)
        for i in range(0, len(seq), 80):
            f.write(seq[i:i+80] + "\n")

main()
