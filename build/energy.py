#!/usr/bin/env python3
"""Reflection estimate: total energy left in domain after a point-source pulse
has had time to hit the boundary, normalized the same way for old/new builds."""
import glob
import math
import sys

d = sys.argv[1]
nx, ny = (int(v) for v in sys.argv[2].split(","))
comp = sys.argv[3] if len(sys.argv) > 3 else "Ez"
files = glob.glob("%s/*name=%s].txt" % (d, comp))
f = [[0.0] * ny for _ in range(nx)]
with open(files[0]) as fh:
    for line in fh:
        p = line.split()
        if not p:
            continue
        f[int(p[0])][int(p[1])] = float(p[2])
# energy proxy: sum of squares
e = sum(v * v for row in f for v in row)
print("sumsq=%.9e" % e)
