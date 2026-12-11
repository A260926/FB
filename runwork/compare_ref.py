#!/usr/bin/env python3
# Reads bottom-row humidity from refined .out files, interpolates to the coarse
# (nx=30) node positions, and reports convergence against the finest solution.
import glob
import os
import sys


def read_humidity(path):
    vals = []
    capture = False
    with open(path) as f:
        for line in f:
            if "DofManager output" in line:
                capture = True
                continue
            if capture and "dof 14" in line:
                vals.append(float(line.split()[3]))
    return vals


def main(runwork):
    # bottom rows: first nx+1 entries
    coarse_nx = 30
    L = 0.1
    grids = {}
    for nx in (30, 60, 120, 240):
        h = read_humidity(os.path.join(runwork, f"ref{nx}.out"))
        bottom = h[: nx + 1]
        grids[nx] = bottom

    coarse_x = [i * L / coarse_nx for i in range(coarse_nx + 1)]

    def interp(nx):
        xs = [i * L / nx for i in range(nx + 1)]
        ys = grids[nx]
        out = []
        j = 0
        for x in coarse_x:
            while j < nx - 1 and xs[j + 1] < x:
                j += 1
            if x <= xs[0]:
                out.append(ys[0]); continue
            if x >= xs[-1]:
                out.append(ys[-1]); continue
            # xs[j] <= x <= xs[j+1]
            while j < nx - 1 and xs[j + 1] < x:
                j += 1
            t = (x - xs[j]) / (xs[j + 1] - xs[j])
            out.append(ys[j] + t * (ys[j + 1] - ys[j]))
        return out

    i30 = interp(30)
    i60 = interp(60)
    i120 = interp(120)
    i240 = interp(240)

    def diff(a, b):
        return max(abs(x - y) for x, y in zip(a, b))

    print("max|H60-H30|  = %.3e" % diff(i60, i30))
    print("max|H120-H60| = %.3e" % diff(i120, i60))
    print("max|H240-H120|= %.3e" % diff(i240, i120))
    print("max|H30-H240| (coarse vs finest ref) = %.3e" % diff(i30, i240))
    # Richardson-extrapolated reference, assuming O(h^2) spatial and O(dt^2) temporal
    rich = [i240[i] + (i240[i] - i120[i]) / 3.0 for i in range(len(i240))]
    print("max|H30 - Richardson ref| = %.3e" % diff(i30, rich))
    print("max|H240 - Richardson ref|= %.3e" % diff(i240, rich))


if __name__ == "__main__":
    main(sys.argv[1])
