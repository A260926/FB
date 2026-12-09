#!/usr/bin/env python3
"""Small helpers used by the validation cases: read fdtd3d text dumps and
report TF/SF leakage or axis-swap asymmetry."""
import glob
import sys

import numpy as np


def load(dirname, comp, shape):
    files = glob.glob("%s/*name=%s].txt" % (dirname, comp))
    if not files:
        raise SystemExit("no dump for %s in %s" % (comp, dirname))
    a = np.loadtxt(files[0], ndmin=2)
    f = np.zeros(shape)
    dim = len(shape)
    f[tuple(a[:, i].astype(int) for i in range(dim))] = a[:, dim]
    return f


def leakage(dirname, comps, shape, pml, tfsf):
    tot = 0.0
    scat = 0.0
    for c in comps:
        f = load(dirname, c, shape)
        inner = tuple(slice(tfsf + 2, n - tfsf - 2) for n in shape)
        mask = np.zeros(shape, bool)
        mask[tuple(slice(pml + 1, n - pml - 1) for n in shape)] = True
        mask[tuple(slice(tfsf - 1, n - tfsf + 1) for n in shape)] = False
        tot = max(tot, np.abs(f[inner]).max())
        scat = max(scat, np.abs(f[mask]).max())
    return scat / tot if tot > 0 else float("inf")


def swap_asymmetry(dirname, comp, shape):
    f = load(dirname, comp, shape)
    axes = (1, 0) + tuple(range(2, len(shape)))
    return np.abs(f - f.transpose(axes)).max() / np.abs(f).max()


if __name__ == "__main__":
    kind = sys.argv[1]
    d = sys.argv[2]
    shape = tuple(int(v) for v in sys.argv[3].split(","))
    if kind == "leak":
        comps = sys.argv[4].split(",")
        print("%.3e" % leakage(d, comps, shape, int(sys.argv[5]), int(sys.argv[6])))
    else:
        print("%.3e" % swap_asymmetry(d, sys.argv[4], shape))
