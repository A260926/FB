#!/usr/bin/env python3
"""Compare the rolling-column algorithm against the full-array reference,
both in Python doubles, to isolate logic errors from C/FMA effects."""
import math
import random


def full_array(vals, w, h, niter, lam):
    Nr, Nc = h, w
    Ne = Nr * Nc
    img = [0.0] * Ne
    for j in range(Nc):
        for i in range(Nr):
            img[i + Nr * j] = math.exp(vals[i * w + j] / 255.0)

    def coeff(Jc, Jn, Js, Jw, Je, q0sqr):
        dN, dS, dW, dE = Jn - Jc, Js - Jc, Jw - Jc, Je - Jc
        G2 = (dN*dN + dS*dS + dW*dW + dE*dE) / (Jc*Jc)
        L = (dN + dS + dW + dE) / Jc
        num = 0.5*G2 - (1.0/16.0)*(L*L)
        den = 1 + .25*L
        qsqr = num/(den*den)
        den2 = (qsqr-q0sqr)/(q0sqr*(1+q0sqr))
        c = 1.0/(1.0+den2)
        return min(1.0, max(0.0, c))

    for _ in range(niter):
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
                cN = c[k] if i == 0 else c[k-1]
                cS = c[k] if i == Nr-1 else c[k+1]
                cW = c[k] if j == 0 else c[k-Nr]
                cE = c[k] if j == Nc-1 else c[k+Nr]
                D = cN*d[0][k] + cS*d[1][k] + cW*d[2][k] + cE*d[3][k]
                nxt[k] = img[k] + 0.25*lam*D
        img = nxt

    out = [0]*Ne
    for j in range(Nc):
        for i in range(Nr):
            out[i*w+j] = math.log(img[i+Nr*j])*255.0
    return out, img


def rolling(vals, w, h, niter, lam):
    Nr, Nc = h, w
    Ne = Nr * Nc
    img = [0.0] * Ne
    for j in range(Nc):
        for i in range(Nr):
            img[i + Nr * j] = math.exp(vals[i * w + j] / 255.0)

    def coeff(Jc, Jn, Js, Jw, Je, q0sqr):
        dN, dS, dW, dE = Jn - Jc, Js - Jc, Jw - Jc, Je - Jc
        G2 = (dN*dN + dS*dS + dW*dW + dE*dE) / (Jc*Jc)
        L = (dN + dS + dW + dE) / Jc
        num = 0.5*G2 - (1.0/16.0)*(L*L)
        den = 1 + .25*L
        qsqr = num/(den*den)
        den2 = (qsqr-q0sqr)/(q0sqr*(1+q0sqr))
        c = 1.0/(1.0+den2)
        return min(1.0, max(0.0, c))

    bufA, bufB = [0.0]*Nr, [0.0]*Nr
    cA, cB, cC = [0.0]*Nr, [0.0]*Nr, [0.0]*Nr

    for _ in range(niter):
        s = sum(img)
        s2 = sum(x*x for x in img)
        mean = s/Ne
        var = s2/Ne - mean*mean
        q0sqr = var/(mean*mean)

        for i in range(Nr):
            bufA[i] = img[i]
        west, cur = None, bufA
        cwest, ccur, ceast = None, cA, cB
        for i in range(Nr):
            jc = cur[i]
            jn = cur[0 if i == 0 else i-1]
            js = cur[Nr-1 if i == Nr-1 else i+1]
            ccur[i] = coeff(jc, jn, js, jc, img[i+Nr] if Nc > 1 else jc, q0sqr)

        for j in range(Nc):
            if j < Nc-1:
                for i in range(Nr):
                    jc = img[i + Nr*(j+1)]
                    jn = img[(0 if i == 0 else i-1) + Nr*(j+1)]
                    js = img[(Nr-1 if i == Nr-1 else i+1) + Nr*(j+1)]
                    jw = cur[i]
                    je = jc if j+1 == Nc-1 else img[i + Nr*(j+2)]
                    ceast[i] = coeff(jc, jn, js, jw, je, q0sqr)
            for i in range(Nr):
                k = i + Nr*j
                jc = cur[i]
                jn = cur[0 if i == 0 else i-1]
                js = cur[Nr-1 if i == Nr-1 else i+1]
                jw = jc if j == 0 else west[i]
                je = jc if j == Nc-1 else img[i + Nr*(j+1)]
                dN, dS, dW, dE = jn-jc, js-jc, jw-jc, je-jc
                cN = ccur[0 if i == 0 else i-1] if i else ccur[0]
                cN = ccur[i] if i == 0 else ccur[i-1]
                cS = ccur[i] if i == Nr-1 else ccur[i+1]
                cW = ccur[i] if j == 0 else cwest[i]
                cE = ccur[i] if j == Nc-1 else ceast[i]
                D = cN*dN + cS*dS + cW*dW + cE*dE
                img[k] = jc + 0.25*lam*D
            if j < Nc-1:
                oldwest, oldcwest = west, cwest
                west = cur
                cur = bufB if oldwest is None else oldwest
                for i in range(Nr):
                    cur[i] = img[i + Nr*(j+1)]
                cwest = ccur
                ccur = ceast
                ceast = cC if oldcwest is None else oldcwest

    out = [0]*Ne
    for j in range(Nc):
        for i in range(Nr):
            out[i*w+j] = math.log(img[i+Nr*j])*255.0
    return out, img


rng = random.Random(20261211)
for (w, h, niter, lam, kind) in ((8, 8, 3, 0.25, "rand"),
                                 (128, 128, 10, 0.25, "ord"),
                                 (96, 96, 12, 0.3, "bright"),
                                 (96, 96, 60, 0.2, "dark"),
                                 (512, 128, 6, 0.25, "wide")):
    if kind == "rand":
        vals = [rng.randint(0, 255) for _ in range(w*h)]
    elif kind == "ord":
        base = [60 + 80 * (((x // 16) + (y // 16)) % 2)
                for y in range(h) for x in range(w)]
        vals = [max(0, min(255, v + rng.randint(-25, 25))) for v in base]
    elif kind == "bright":
        vals = [max(0, min(255, 205 + rng.randint(-18, 45)))
                for _ in range(h*w)]
    elif kind == "dark":
        vals = [max(0, min(255, 22 + rng.randint(-6, 6))) for _ in range(h*w)]
    else:
        vals = []
        for y in range(h):
            for x in range(w):
                v = 50 + 120 * (x // 64 % 2) + rng.randint(-30, 30)
                vals.append(max(0, min(255, v)))
    o1, raw1 = full_array(vals, w, h, niter, lam)
    o2, raw2 = rolling(vals, w, h, niter, lam)
    maxd = max(abs(a-b) for a, b in zip(raw1, raw2))
    maxg = max(abs(a-b) for a, b in zip(o1, o2))
    print(f"{kind} {w}x{h} it={niter}: max raw-state diff={maxd:.3e} "
          f"max gray diff={maxg}")
