#!/usr/bin/env python3
"""Print asymmetry details for a 2D dump."""
import glob
import sys

path = sys.argv[1]
nx, ny = int(sys.argv[2]), int(sys.argv[3])
comp = sys.argv[4]
f = [[0.0] * ny for _ in range(nx)]
files = glob.glob("%s/*name=%s].txt" % (path, comp))
with open(files[0]) as fh:
    for line in fh:
        p = line.split()
        if not p:
            continue
        f[int(p[0])][int(p[1])] = float(p[2])
mx = 0.0
peak = max(abs(v) for row in f for v in row)
loc = None
for i in range(nx):
    for j in range(ny):
        d = abs(f[i][j] - f[j][i])
        if d > mx:
            mx = d
            loc = (i, j, f[i][j], f[j][i])
print("peak", peak, "maxdiff", mx, "rel", mx / peak, "at", loc)
# column/row profile of maxima
import collections
for j in [0, 1, 2, 5, 10, 20, 40, 60, 70, 80]:
    print("row/col", j, "max|f[%d][:]|"%j, max(abs(f[j][k]) for k in range(ny)),
          "max|f[:][%d]|"%j, max(abs(f[k][j]) for k in range(nx)))
