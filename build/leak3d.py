#!/usr/bin/env python3
"""3D TF/SF leakage: max scattered-region |E| / max total-region |E|, using a 3D box shell."""
import glob
import sys

import os

d = sys.argv[1]
nx, ny, nz = (int(v) for v in sys.argv[2].split(","))
comps = sys.argv[3].split(",")
pml = int(sys.argv[4])
tfsf = int(sys.argv[5])


def load(comp):
    files = glob.glob("%s/*name=%s].txt" % (d, comp))
    if not files:
        raise SystemExit("no dump for %s" % comp)
    f = [0.0] * (nx * ny * nz)
    with open(files[0]) as fh:
        for line in fh:
            p = line.split()
            if not p:
                continue
            i, j, k = int(p[0]), int(p[1]), int(p[2])
            f[(i * ny + j) * nz + k] = float(p[3])
    return f


def inside(idx, lo, hi):
    return all(lo <= idx[a] < hi[a] for a in range(3))


tot = 0.0
scat = 0.0
for c in comps:
    f = load(c)
    for i in range(nx):
        for j in range(ny):
            for k in range(nz):
                v = abs(f[(i * ny + j) * nz + k])
                idx = (i, j, k)
                in_tot = (tfsf + 2 <= i < nx - tfsf - 2 and
                          tfsf + 2 <= j < ny - tfsf - 2 and
                          tfsf + 2 <= k < nz - tfsf - 2)
                in_pml = (pml + 1 <= i < nx - pml - 1 and
                          pml + 1 <= j < ny - pml - 1 and
                          pml + 1 <= k < nz - pml - 1)
                in_tfsf = (tfsf - 1 <= i < nx - tfsf + 1 and
                           tfsf - 1 <= j < ny - tfsf + 1 and
                           tfsf - 1 <= k < nz - tfsf + 1)
                if in_tot:
                    tot = max(tot, v)
                if in_pml and not in_tfsf:
                    scat = max(scat, v)
print("leak=%.3e tot=%.6f scat=%.3e" % ((scat / tot if tot else float("inf")), tot, scat))
