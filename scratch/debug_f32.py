#!/usr/bin/env python3
"""Emulate the C tool's numeric path in Python: double arithmetic, but the
image state is rounded to binary32 after every iteration (as the C fp=float
buffers do). Compare against the actual C binary output to confirm that the
per-iteration float truncation explains the discrepancy."""
import math
import os
import random
import struct
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from verify import read_pgm, write_pgm, SRAD

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def sim(vals, w, h, niter, lam):
    Nr, Nc = h, w
    Ne = Nr * Nc
    img = [f32(math.exp(vals[i*w+j] / 255.0)) for j in range(Nc) for i in range(Nr)]
    # above list is column-major already (j outer, i inner)
    for _ in range(niter):
        s = 0.0
        s2 = 0.0
        for x in img:
            s += x
            s2 += x*x
        mean = s/Ne
        var = s2/Ne - mean*mean
        q0sqr = var/(mean*mean)
        c = [0.0]*Ne
        d = [[0.0]*Ne for _ in range(4)]
        for j in range(Nc):
            for i in range(Nr):
                k = i + Nr*j
                jc = img[k]
                jn = img[(i if i == 0 else i-1) + Nr*j]
                js = img[(i if i == Nr-1 else i+1) + Nr*j]
                jw = jc if j == 0 else img[i + Nr*(j-1)]
                je = jc if j == Nc-1 else img[i + Nr*(j+1)]
                dN, dS, dW, dE = jn-jc, js-jc, jw-jc, je-jc
                d[0][k], d[1][k], d[2][k], d[3][k] = dN, dS, dW, dE
                G2 = (dN*dN+dS*dS+dW*dW+dE*dE)/(jc*jc)
                L = (dN+dS+dW+dE)/jc
                num = .5*G2 - (1/16)*L*L
                den = 1 + .25*L
                qsqr = num/(den*den)
                den2 = (qsqr-q0sqr)/(q0sqr*(1+q0sqr))
                cc = 1/(1+den2)
                c[k] = min(1.0, max(0.0, cc))
        nxt = [0.0]*Ne
        for j in range(Nc):
            for i in range(Nr):
                k = i + Nr*j
                cN = c[k]
                cS = c[k] if i == Nr-1 else c[k+1]
                cW = c[k]
                cE = c[k] if j == Nc-1 else c[k+Nr]
                D = cN*d[0][k] + cS*d[1][k] + cW*d[2][k] + cE*d[3][k]
                nxt[k] = f32(img[k] + 0.25*lam*D)
        img = nxt
    out = [0]*Ne
    for j in range(Nc):
        for i in range(Nr):
            out[i*w+j] = int(round(math.log(img[i+Nr*j])*255.0))
    return out


def main():
    rng = random.Random(20261211)
    w = h = 128
    base = [60 + 80 * (((x // 16) + (y // 16)) % 2)
            for y in range(h) for x in range(w)]
    vals = [max(0, min(255, v + rng.randint(-25, 25))) for v in base]

    outdir = os.path.join(REPO, "scratch", "results")
    os.makedirs(outdir, exist_ok=True)
    src = os.path.join(outdir, "f32sim.pgm")
    got_path = os.path.join(outdir, "f32sim.out.pgm")
    write_pgm(src, w, h, vals)
    subprocess.run([SRAD, "10", "0.25", str(h), str(w), "1", src, got_path],
                   check=True, capture_output=True)
    _, _, _, got = read_pgm(got_path)
    simout = sim(vals, w, h, 10, 0.25)
    hist = {}
    for a, b in zip(simout, got):
        hist[b-a] = hist.get(b-a, 0) + 1
    print("C-vs-f32sim histogram:", sorted(hist.items()))


if __name__ == "__main__":
    main()
