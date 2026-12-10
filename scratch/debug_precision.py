#!/usr/bin/env python3
"""Test storage precision requirements: emulate per-iteration state rounded to
narrow floating-point formats and measure gray-level error vs full double."""
import math
import random
import struct


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def make_rounder(frac_bits):
    """Round a double to a float with 11 exponent bits and ``frac_bits``
    stored fraction bits (IEEE-754 style, kept in a normal Python float).
    frac_bits=23 matches binary32 rounding for normal values in [1,4)."""

    def rnd(x):
        if x == 0.0:
            return 0.0
        bits = struct.unpack("<Q", struct.pack("<d", x))[0]
        exp = (bits >> 52) & 0x7FF
        frac = bits & ((1 << 52) - 1)
        sign = bits >> 63
        if exp == 0:  # subnormal input: all our values are normal, keep simple
            return x
        shift = 52 - frac_bits
        if shift <= 0:
            return x
        q = 1 << shift
        half = q >> 1
        low = frac & (q - 1)
        rounded = frac - low
        if low > half or (low == half and ((frac >> shift) & 1)):  # ties to even
            rounded += q
        new_bits = (sign << 63) | (exp << 52) | rounded
        return struct.unpack("<d", struct.pack("<Q", new_bits))[0]

    return rnd


def run(vals, w, h, niter, lam, store):
    Nr, Nc = h, w
    Ne = Nr * Nc
    img = [store(math.exp(vals[i*w+j] / 255.0))
           for j in range(Nc) for i in range(Nr)]
    ref = [math.exp(vals[i*w+j] / 255.0)
           for j in range(Nc) for i in range(Nr)]

    def coeff(jc, jn, js, jw, je, q0sqr):
        dN, dS, dW, dE = jn-jc, js-jc, jw-jc, je-jc
        G2 = (dN*dN+dS*dS+dW*dW+dE*dE)/(jc*jc)
        L = (dN+dS+dW+dE)/jc
        num = .5*G2 - (1/16)*L*L
        den = 1 + .25*L
        qsqr = num/(den*den)
        den2 = (qsqr-q0sqr)/(q0sqr*(1+q0sqr))
        return min(1.0, max(0.0, 1/(1+den2)))

    for it in range(niter):
        s = sum(img)
        s2 = sum(x*x for x in img)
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
                d[0][k], d[1][k], d[2][k], d[3][k] = jn-jc, js-jc, jw-jc, je-jc
                c[k] = coeff(jc, jn, js, jw, je, q0sqr)
        nxt = [0.0]*Ne
        for j in range(Nc):
            for i in range(Nr):
                k = i + Nr*j
                cN = c[k]
                cS = c[k] if i == Nr-1 else c[k+1]
                cW = c[k]
                cE = c[k] if j == Nc-1 else c[k+Nr]
                D = cN*d[0][k]+cS*d[1][k]+cW*d[2][k]+cE*d[3][k]
                nxt[k] = store(img[k] + 0.25*lam*D)
        img = nxt

        # full-double reference, same iteration
        s = sum(ref)
        s2 = sum(x*x for x in ref)
        mean = s/Ne
        var = s2/Ne - mean*mean
        q0sqr = var/(mean*mean)
        c = [0.0]*Ne
        d = [[0.0]*Ne for _ in range(4)]
        for j in range(Nc):
            for i in range(Nr):
                k = i + Nr*j
                jc = ref[k]
                jn = ref[(i if i == 0 else i-1) + Nr*j]
                js = ref[(i if i == Nr-1 else i+1) + Nr*j]
                jw = jc if j == 0 else ref[i + Nr*(j-1)]
                je = jc if j == Nc-1 else ref[i + Nr*(j+1)]
                d[0][k], d[1][k], d[2][k], d[3][k] = jn-jc, js-jc, jw-jc, je-jc
                c[k] = coeff(jc, jn, js, jw, je, q0sqr)
        nxt = [0.0]*Ne
        for j in range(Nc):
            for i in range(Nr):
                k = i + Nr*j
                cN = c[k]
                cS = c[k] if i == Nr-1 else c[k+1]
                cW = c[k]
                cE = c[k] if j == Nc-1 else c[k+Nr]
                D = cN*d[0][k]+cS*d[1][k]+cW*d[2][k]+cE*d[3][k]
                nxt[k] = ref[k] + 0.25*lam*D
        ref = nxt

    errs = []
    for j in range(Nc):
        for i in range(Nr):
            k = i + Nr*j
            g_img = int(round(math.log(img[k])*255.0))
            g_ref = int(round(math.log(ref[k])*255.0))
            errs.append(g_img - g_ref)
    off = sum(1 for e in errs if e)
    return max(abs(e) for e in errs), off, len(errs)


def scenarios():
    rng = random.Random(20261211)
    out = []
    w = h = 128
    base = [60 + 80 * (((x // 16) + (y // 16)) % 2)
            for y in range(h) for x in range(w)]
    out.append(("ordinary_128", w, h,
                [max(0, min(255, v + rng.randint(-25, 25))) for v in base], 10, 0.25))
    w = h = 96
    out.append(("bright_96", w, h,
                [max(0, min(255, 205 + rng.randint(-18, 45))) for _ in range(w*h)],
                12, 0.3))
    out.append(("dark_96", w, h,
                [max(0, min(255, 22 + rng.randint(-6, 6))) for _ in range(w*h)],
                60, 0.2))
    w, h = 512, 128
    vals = []
    for y in range(h):
        for x in range(w):
            v = 50 + 120 * (x // 64 % 2) + rng.randint(-30, 30)
            vals.append(max(0, min(255, v)))
    out.append(("wide_512x128", w, h, vals, 6, 0.25))
    return out


if __name__ == "__main__":
    for bits in (23, 28, 32, 36, 40):
        store = make_rounder(bits)
        print(f"--- fraction {bits} bits (packed width "
              f"{(1+11+bits+7)//8} bytes/value) ---")
        for label, w, h, vals, niter, lam in scenarios():
            mx, off, n = run(vals, w, h, niter, lam, store)
            print(f"  {label:14s} max|d|={mx:3d} off={off:6d}/{n} "
                  f"({100*off/n:.4f}%)")
