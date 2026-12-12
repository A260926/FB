#!/usr/bin/env python3
"""Pure-python replacement for Examples/validation/field_stats.py (no numpy)."""
import glob
import sys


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


def leakage(dirname, comps, shape, pml, tfsf):
    tot = 0.0
    scat = 0.0
    for c in comps:
        f = load(dirname, c, shape)
        for flat in range(len(f)):
            idx = []
            r = flat
            for d in reversed(range(len(shape))):
                idx.append(r % shape[d])
                r //= shape[d]
            idx.reverse()
            v = abs(f[flat])
            if all(tfsf + 2 <= idx[d] < shape[d] - tfsf - 2 for d in range(len(shape))):
                tot = max(tot, v)
            in_mask = all(pml + 1 <= idx[d] < shape[d] - pml - 1 for d in range(len(shape)))
            in_tfsf = all(tfsf - 1 <= idx[d] < shape[d] - tfsf + 1 for d in range(len(shape)))
            if in_mask and not in_tfsf:
                scat = max(scat, v)
    return scat / tot if tot > 0 else float("inf")


def swap_asymmetry(dirname, comp, shape):
    f = load(dirname, comp, shape)
    m = 0.0
    n = 0.0
    for flat in range(len(f)):
        idx = []
        r = flat
        for d in reversed(range(len(shape))):
            idx.append(r % shape[d])
            r //= shape[d]
        idx.reverse()
        swapped = list(idx)
        swapped[0], swapped[1] = idx[1], idx[0]
        sflat = 0
        for d in range(len(shape)):
            sflat = sflat * shape[d] + swapped[d]
        v = f[flat]
        m = max(m, abs(v - f[sflat]))
        n = max(n, abs(v))
    return m / n


if __name__ == "__main__":
    kind = sys.argv[1]
    d = sys.argv[2]
    shape = tuple(int(v) for v in sys.argv[3].split(","))
    if kind == "leak":
        comps = sys.argv[4].split(",")
        print("%.3e" % leakage(d, comps, shape, int(sys.argv[5]), int(sys.argv[6])))
    else:
        print("%.3e" % swap_asymmetry(d, sys.argv[4], shape))
