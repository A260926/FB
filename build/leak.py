#!/usr/bin/env python3
"""Pure-python TF/SF electric-field residual check.

Reports max |E| inside the total-field region and max |E| in the
scattered (total-field border / outer PML-adjacent) band, like
Examples/validation/field_stats.py does.
"""
import glob
import sys


def load(dirname, comp, shape):
    files = glob.glob("%s/*name=%s].txt" % (dirname, comp))
    if not files:
        raise SystemExit("no dump for %s in %s" % (comp, dirname))
    nx, ny = shape
    f = [[0.0] * ny for _ in range(nx)]
    with open(files[0]) as fh:
        for line in fh:
            p = line.split()
            if not p:
                continue
            f[int(p[0])][int(p[1])] = float(p[2])
    return f


def leakage(dirname, comps, shape, pml, tfsf):
    tot = 0.0
    scat = 0.0
    peak_at = None
    for c in comps:
        f = load(dirname, c, shape)
        nx, ny = shape
        for i in range(nx):
            for j in range(ny):
                v = abs(f[i][j])
                if tfsf + 2 <= i < nx - tfsf - 2 and tfsf + 2 <= j < ny - tfsf - 2:
                    if v > tot:
                        tot = v
                        peak_at = (i, j)
                in_mask = pml + 1 <= i < nx - pml - 1 and pml + 1 <= j < ny - pml - 1
                in_tfsf = tfsf - 1 <= i < nx - tfsf + 1 and tfsf - 1 <= j < ny - tfsf + 1
                if in_mask and not in_tfsf:
                    scat = max(scat, v)
    return scat / tot if tot > 0 else float("inf"), tot, scat, peak_at


if __name__ == "__main__":
    kind = sys.argv[1]
    d = sys.argv[2]
    shape = tuple(int(v) for v in sys.argv[3].split(","))
    comps = sys.argv[4].split(",")
    pml = int(sys.argv[5])
    tfsf = int(sys.argv[6])
    ratio, tot, scat, at = leakage(d, comps, shape, pml, tfsf)
    print("leak=%.3e tot=%.6f scat=%.3e peak_at=%s" % (ratio, tot, scat, at))
