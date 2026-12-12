#!/usr/bin/env python3
"""Analyze amplitude of E and H inside total-field region, split into forward/backward
waves by comparing against the incident wave (phase-slaved max over space)."""
import glob
import sys
import math


def load(dirname, comp, shape):
    files = glob.glob("%s/*name=%s].txt" % (dirname, comp))
    if not files:
        raise SystemExit("no dump for %s in %s" % (comp, dirname))
    dim = len(shape)
    n = 1
    for s in shape:
        n *= s
    f = [0.0] * n
    with open(files[0]) as fh:
        for line in fh:
            p = line.split()
            if not p:
                continue
            idx = [int(v) for v in p[:dim]]
            flat = 0
            for d in range(dim):
                flat = flat * shape[d] + idx[d]
            f[flat] = float(p[dim])
    return f


def maxabs(f, shape, lo, hi):
    """max |f| over i,j in [lo,hi) interior."""
    m = 0.0
    at = None
    for i in range(lo, hi):
        for j in range(lo, hi):
            v = abs(f[i * shape[1] + j])
            if v > m:
                m = v
                at = (i, j)
    return m, at


if __name__ == "__main__":
    kind = sys.argv[1]
    d = sys.argv[2]
    nx, ny = (int(v) for v in sys.argv[3].split(","))
    shape = (nx, ny)
    if kind == "amp":
        pml = int(sys.argv[4])
        tfsf = int(sys.argv[5])
        lo, hi = tfsf + 2, nx - tfsf - 2
        for comp in sys.argv[6].split(","):
            f = load(d, comp, shape)
            m, at = maxabs(f, shape, lo, hi)
            print("%s max|%s| = %.6f at %s" % (d, comp, m, at))
