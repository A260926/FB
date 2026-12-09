#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# Generates the 50-digit Decimal golden step-response vectors used by
# tools/validate_golden.cpp. The reference uses a textbook bilinear transform
# evaluated entirely in 50-digit decimal arithmetic, independent of the C++
# engine's factored/increment implementation. Run with CPython 3 (no deps):
#   python3 tools/golden_gen.py
import math
import os
import csv
from decimal import Decimal, getcontext

getcontext().prec = 50
D = Decimal
ZERO, ONE, TWO, FOUR = D(0), D(1), D(2), D(4)
PI = D("3.1415926535897932384626433832795028841971693993751")
LN10 = D("2.3025850929940456840179914546843642076011014886288")


def dsin(x):
    t, s, x2, k = x, x, x*x, 3
    while abs(t) > D("1e-46"):
        t = -t*x2/D(k*(k-1)); s += t; k += 2
    return s


def dcos(x):
    t, s, x2, k = ONE, ONE, x*x, 2
    while abs(t) > D("1e-46"):
        t = -t*x2/D(k*(k-1)); s += t; k += 2
    return s


def dtan(x):
    return dsin(x)/dcos(x)


def dasinh(x):
    return (x + (x*x + ONE).sqrt()).ln()


def butter_poles(n):
    pairs, single = [], None
    for i in range(n//2):
        th = PI/TWO + D(2*i+1)*PI/D(2*n)
        pairs.append((dcos(th), dsin(th)))
    if n & 1:
        single = -ONE
    return pairs, single


def cheb1_poles(n, rdb):
    # eps = sqrt(10^(rdb/10) - 1)
    x = D(math.exp(float(-rdb)*0.1*math.log(10.0)))   # x = 10^(-rdb/10)
    eps = (ONE/x - ONE).sqrt()
    v0 = dasinh(ONE/eps)/n
    ev = v0.exp()
    sh, ch = (ev - ONE/ev)/TWO, (ev + ONE/ev)/TWO
    pairs, single = [], None
    for i in range(n//2):
        # Match the C++ prototype indexing k = 2i+1-n so the section ordering
        # (and therefore the normalization placement) is identical.
        k = 2*i+1 - n
        ang = D(k)*PI/D(2*n)
        pairs.append((-sh*dcos(ang), ch*dsin(ang)))
    if n & 1:
        single = -sh
    return pairs, single


def d_build(cheb, n, hp, q, rdb):
    q2 = q*q
    pairs, single = (cheb1_poles(n, rdb) if cheb else butter_poles(n))
    secs, P = [], ONE
    for (a, b) in pairs:
        g = a*a + b*b
        d0 = ONE - TWO*a*q + g*q2
        d1 = FOUR*q*(g*q - a)/d0
        ga = -FOUR*a*q/d0
        a1, a2 = d1-TWO, ONE-ga
        if not hp:
            D0 = ONE+a1+a2
            b0, b1, b2 = D0/FOUR, D0/TWO, D0/FOUR
        else:
            K = q2/d0
            b0, b1, b2 = K, -TWO*K, K
        secs.append(("b", b0, b1, b2, a1, a2))
    if single is not None:
        a = single
        den = ONE - a*q
        dd = -TWO*a*q/den
        a1 = dd-ONE
        if not hp:
            D0 = ONE+a1
            b0, b1 = D0/TWO, D0/TWO
            P = P/(-a)
        else:
            K = ONE/den
            b0, b1 = K, -K
        secs.append(("s", b0, b1, ZERO, a1, ZERO))
    g0 = ONE
    if cheb and not (n & 1):
        g0 = D(10) ** (-D(rdb)/D(20))
    if hp:
        hny = ONE
        for (t, cb0, cb1, cb2, ca1, ca2) in secs:
            hny *= (cb0 - cb1 + cb2)/(ONE - ca1 + ca2)
        scl = g0/hny
    else:
        scl = g0
    t, b0, b1, b2, a1, a2 = secs[0]
    secs[0] = (t, b0*scl, b1*scl, b2*scl, a1, a2)
    return secs


def d_step(cheb, n, hp, q, rdb, N):
    secs = d_build(cheb, n, hp, q, rdb)
    st = [[ZERO, ZERO] for _ in secs]
    out = []
    for _ in range(N):
        y = ONE
        for i, s in enumerate(secs):
            t, b0, b1, b2, a1, a2 = s
            v1, v2 = st[i]
            w = y - a1*v1 - a2*v2
            if t == "b":
                o = b0*w + b1*v1 + b2*v2
            else:
                o = b0*w + b1*v1
            st[i] = [w, v1]
            y = o
        out.append(y)
    return out


def sample_indices(N):
    idx = set()
    for k in range(0, min(N, 2000)):
        idx.add(k)
    k = 10
    while k < N:
        idx.add(min(N-1, k)); idx.add(min(N-1, k+1))
        k = int(k*1.25)+1
    idx.add(N-1)
    return sorted(idx)


def main():
    rdb = D("0.5")
    # (name, cheb, hp, order, fs, fc, seconds)
    cases = [
        ("bw_lp8_50",      0, 0, 8, 50.0, 0.001, 30000),
        ("bw_lp8_200",     0, 0, 8, 200.0, 0.001, 30000),
        ("bw_lp8_1000",    0, 0, 8, 1000.0, 0.001, 30000),
        ("bw_hp8_1000",    0, 1, 8, 1000.0, 0.001, 30000),
        ("bw_lp4_1000",    0, 0, 4, 1000.0, 0.0001, 4000),
        ("bw_hp4_50",      0, 1, 4, 50.0, 0.0001, 30000),
        ("c1_lp9_200",     1, 0, 9, 200.0, 0.002, 80000),
        ("c1_lp8_1000",    1, 0, 8, 1000.0, 0.0005, 8000),
        ("c1_hp9_96000",   1, 1, 9, 96000.0, 0.0001, 3600),
        ("bw_lp16_192k",   0, 0, 16, 192000.0, 0.0001, 200),
        ("bw_hp16_192k",   0, 1, 16, 192000.0, 0.0001, 200),
        ("bw_lp4_192k_fc1",0, 0, 4, 192000.0, 1.0, 2),
        ("bw_lp5_192k_fc1",0, 0, 5, 192000.0, 1.0, 2),
        ("c1_lp4_192k_fc1",1, 0, 4, 192000.0, 1.0, 2),
        ("bw_lp12_1000",   0, 0, 12, 1000.0, 0.001, 8000),
        ("grid_bw_lp4_dd",  0, 0, 4,  100000.0, 0.1, 50),
        ("grid_bw_hp4_dd",  0, 1, 4,  100000.0, 0.1, 50),
        ("grid_bw_lp8_inc", 0, 0, 8,  100000.0, 2.0, 30),
        ("grid_bw_hp8_inc", 0, 1, 8,  100000.0, 2.0, 30),
        ("grid_bw_lp16_fast",0,0,16, 100000.0, 10.0, 20),
        ("grid_bw_hp16_fast",0,1,16, 100000.0, 10.0, 20),
        ("grid_c1_lp7_dd",  1, 0, 7,  100000.0, 0.1, 50),
        ("grid_c1_hp8_dd",  1, 1, 8,  100000.0, 0.1, 50),
        ("grid_c1_lp9_inc", 1, 0, 9,  100000.0, 2.0, 30),
        ("grid_c1_hp10_fast",1,1,10, 100000.0, 10.0, 20),
        ("grid_bw_lp6_mid", 0, 0, 6,  48000.0, 0.48, 40),
        ("grid_bw_hp14_mid",0, 1, 14, 48000.0, 0.48, 40),
        ("grid_bw_lp11_dd", 0, 0, 11, 100000.0, 0.1, 50),
        ("grid_bw_hp13_dd", 0, 1, 13, 100000.0, 0.1, 50),
        ("grid_c1_lp15_dd", 1, 0, 15, 100000.0, 0.1, 50),
    ]
    outdir = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                         os.pardir, "golden")
    outdir = os.path.abspath(outdir)
    os.makedirs(outdir, exist_ok=True)
    manifest = []
    for name, cheb, hp, n, fs, fc, sec in cases:
        Nfull = max(int(sec*fs), 120000)
        N = min(Nfull, 120000)
        q = dtan(PI*D(fc)/D(fs))
        ref = d_step(cheb, n, hp, q, rdb, N)
        idxs = sample_indices(N)
        path = os.path.join(outdir, name + ".csv")
        with open(path, "w", newline="") as fh:
            w = csv.writer(fh)
            for k in idxs:
                w.writerow([k, format(ref[k], "e")])
        manifest.append((name, cheb, hp, n, fs, fc, N, Nfull, len(idxs)))
        print(f"{name:18s} Nfull={Nfull:9d} Nref={N:7d} points={len(idxs):5d} "
              f"tail={float(ref[-1]):.6e}")
    with open(os.path.join(outdir, "manifest.tsv"), "w") as fh:
        for m in manifest:
            fh.write("\t".join(map(str, m)) + "\n")


if __name__ == "__main__":
    main()
