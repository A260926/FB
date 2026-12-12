#!/usr/bin/env python3
"""Fit dumped 2D Ez (TMz, phi=0) against the exact discrete incident wave
sin(w*t - K*x) and report forward amplitude / residual."""
import glob
import math
import sys

path = sys.argv[1]
nx, ny = int(sys.argv[2]), int(sys.argv[3])
t = float(sys.argv[4]) if len(sys.argv) > 4 else 300.0
src = sys.argv[5] if len(sys.argv) > 5 else "Ez"
S = 0.5
lam = 0.01
delta = 0.0005
Nl = lam / delta
w = 2 * math.pi * S / Nl
K = 2 * math.asin(math.sin(w / 2) / S)

files = glob.glob("%s/*name=%s].txt" % (path, src))
f = [[0.0] * ny for _ in range(nx)]
with open(files[0]) as fh:
    for line in fh:
        p = line.split()
        if not p:
            continue
        f[int(p[0])][int(p[1])] = float(p[2])

# x positions: Ez located at (i+0.5, j+0.5) in units of cells.
# incident wave depends only on x for phi=0; use y-averaged profile
prof = []
for i in range(nx):
    s = sum(f[i]) / ny
    prof.append(s)

# fit profile = A*sin(phase0 - K*i) + B*cos(phase0 - K*i)
base = w * t
ss = sc = cc = sy = cy = 0.0
for i in range(20, 60):
    a = math.sin(base - K * i)
    b = math.cos(base - K * i)
    ss += a * a
    sc += a * b
    cc += b * b
    sy += a * prof[i]
    cy += b * prof[i]
det = ss * cc - sc * sc
A = (sy * cc - sc * cy) / det
B = (ss * cy - sy * sc) / det
amp = math.hypot(A, B)
ph = math.atan2(B, A)
res = 0.0
err = []
for i in range(20, 60):
    ex = A * math.sin(base - K * i) + B * math.cos(base - K * i)
    err.append(abs(prof[i] - ex))
    res = max(res, abs(prof[i] - ex))
print("w=%.6f K=%.6f amp=%.6f phase=%.6f maxres=%.3e" % (w, K, amp, ph, res))
for i in range(15, 65, 5):
    print("i=%d prof=%.6f" % (i, prof[i]))
