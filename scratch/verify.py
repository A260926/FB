#!/usr/bin/env python3
"""Standalone verification helpers for the SRAD tool (no third-party deps)."""
import os
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRAD = os.path.join(REPO, "srad")
PHANTOM = os.path.join(REPO, "examples", "phantom.pgm")


def read_pgm(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:2] == b"P5":
        raise SystemExit("P5 not needed in tests")
    lines = []
    for line in data.splitlines():
        h = line.find(b"#")
        if h >= 0:
            line = line[:h]
        lines.append(line)
    toks = b"\n".join(lines).split()
    assert toks[0] == b"P2"
    w, h, mx = int(toks[1]), int(toks[2]), int(toks[3])
    vals = list(map(int, toks[4:]))
    return w, h, mx, vals


def write_pgm(path, w, h, vals, maxval=255):
    parts = [b"P2\n", f"{w} {h}\n".encode(), f"{maxval}\n".encode()]
    line = []
    for v in vals:
        line.append(str(v).encode())
        if len(line) == 20:
            parts.append(b" ".join(line) + b"\n")
            line = []
    if line:
        parts.append(b" ".join(line) + b"\n")
    with open(path, "wb") as f:
        f.write(b"".join(parts))


def run_srad(args):
    r = subprocess.run([SRAD] + [str(a) for a in args],
                       capture_output=True, text=True)
    if r.returncode != 0:
        sys.stdout.write(r.stdout)
        sys.stderr.write(r.stderr)
        raise SystemExit(f"srad failed: {args}")
    return r


def hist_diff(a, b):
    h = {}
    maxd = 0
    for x, y in zip(a, b):
        d = y - x
        h[d] = h.get(d, 0) + 1
        maxd = max(maxd, abs(d))
    return h, maxd


def cmd_identity(outdir):
    out = os.path.join(outdir, "zero.pgm")
    run_srad([0, 0.5, 240, 256, 2, PHANTOM, out])
    w, h, mx, a = read_pgm(PHANTOM)
    w2, h2, _, b = read_pgm(out)
    assert (w, h) == (w2, h2)
    changed = sum(1 for x, y in zip(a, b) if x != y)
    print(f"identity: {changed}/{len(a)} pixels changed "
          f"({100*changed/len(a):.3f}%)")
    return changed == 0


def cmd_threads(outdir):
    outs = []
    for t in (1, 2, 3, 4):
        p = os.path.join(outdir, f"t{t}.pgm")
        run_srad([8, 0.25, 240, 256, t, PHANTOM, p])
        outs.append(p)
    ref = open(outs[0], "rb").read()
    ok = True
    for t, p in zip((2, 3, 4), outs[1:]):
        same = open(p, "rb").read() == ref
        print(f"thread {t} byte-identical to thread 1: {same}")
        ok = ok and same
    return ok


def cmd_diff(outdir, niter, lam, rows, cols, vals, w, h, label):
    src = os.path.join(outdir, f"{label}.pgm")
    write_pgm(src, w, h, vals)
    out = os.path.join(outdir, f"{label}.out.pgm")
    run_srad([niter, lam, rows, cols, 1, src, out])
    _, _, _, got = read_pgm(out)
    ref = reference(vals, w, h, niter, lam)
    hist, maxd = hist_diff(ref, got)
    off1 = sum(c for d, c in hist.items() if d != 0)
    worst = sorted(hist.items(), key=lambda kv: -abs(kv[0]))[:5]
    print(f"{label}: max|d|={maxd} off-pixels={off1}/{len(vals)} "
          f"({100*off1/len(vals):.4f}%) histogram={worst}")
    return maxd <= 1 and off1 <= len(vals) * 0.001


def reference(vals, w, h, niter, lam):
    """High-accuracy (double precision, deterministic) SRAD reference.

    ``vals`` are row-major PGM samples (w columns, h rows); the C tool works
    in column-major layout, so the image is transposed on the way in and out.
    """
    import math
    Nr, Nc = h, w
    Ne = Nr * Nc

    def idx(i, j):
        return i + Nr * j

    img = [0.0] * Ne
    for j in range(Nc):
        for i in range(Nr):
            img[idx(i, j)] = math.exp(vals[i * w + j] / 255.0)

    iN = [max(0, i - 1) for i in range(Nr)]
    iS = [min(Nr - 1, i + 1) for i in range(Nr)]
    jW = [max(0, j - 1) for j in range(Nc)]
    jE = [min(Nc - 1, j + 1) for j in range(Nc)]

    for _ in range(niter):
        s = sum(img)
        s2 = sum(x * x for x in img)
        mean = s / Ne
        var = s2 / Ne - mean * mean
        q0sqr = var / (mean * mean)
        c = [0.0] * Ne
        dN = [0.0] * Ne
        dS = [0.0] * Ne
        dW = [0.0] * Ne
        dE = [0.0] * Ne
        for j in range(Nc):
            for i in range(Nr):
                k = idx(i, j)
                jc = img[k]
                n = img[idx(iN[i], j)] - jc
                ss = img[idx(iS[i], j)] - jc
                ww = img[idx(i, jW[j])] - jc
                ee = img[idx(i, jE[j])] - jc
                dN[k], dS[k], dW[k], dE[k] = n, ss, ww, ee
                g2 = (n * n + ss * ss + ww * ww + ee * ee) / (jc * jc)
                L = (n + ss + ww + ee) / jc
                num = 0.5 * g2 - (1.0 / 16.0) * (L * L)
                den = 1 + 0.25 * L
                qsqr = num / (den * den)
                den2 = (qsqr - q0sqr) / (q0sqr * (1 + q0sqr))
                cc = 1.0 / (1.0 + den2)
                c[k] = 0.0 if cc < 0 else (1.0 if cc > 1 else cc)
        for j in range(Nc):
            for i in range(Nr):
                k = idx(i, j)
                # Rodinia model convention: north/west faces use the cell's
                # own coefficient, south/east faces the neighbour's.
                cN = c[k]
                cS = c[idx(iS[i], j)]
                cW = c[k]
                cE = c[idx(i, jE[j])]
                D = cN * dN[k] + cS * dS[k] + cW * dW[k] + cE * dE[k]
                img[k] = img[k] + 0.25 * lam * D
    # transpose back to row-major PGM sample order for comparison
    out = [0] * Ne
    for j in range(Nc):
        for i in range(Nr):
            out[i * w + j] = int(round(math.log(img[idx(i, j)]) * 255.0))
    return out


def make_scenarios():
    import random
    rng = random.Random(20261211)
    scenarios = []

    # ordinary frame, speckle-like
    w = h = 128
    base = [60 + 80 * (((x // 16) + (y // 16)) % 2)
            for y in range(h) for x in range(w)]
    vals = [max(0, min(255, v + rng.randint(-25, 25))) for v in base]
    scenarios.append(("ordinary_128", w, h, vals, 10, 0.25))

    # high-gain bright frame
    w = h = 96
    vals = [max(0, min(255, 205 + rng.randint(-18, 45)))
            for _ in range(h) for _ in range(w)]
    scenarios.append(("bright_96", w, h, vals, 12, 0.3))

    # dark low-contrast frame, many iterations
    w = h = 96
    vals = [max(0, min(255, 22 + rng.randint(-6, 6)))
            for _ in range(h) for _ in range(w)]
    scenarios.append(("dark_96", w, h, vals, 60, 0.2))

    # wide stitched frame
    w, h = 512, 128
    vals = []
    for y in range(h):
        for x in range(w):
            v = 50 + 120 * (x // 64 % 2) + rng.randint(-30, 30)
            vals.append(max(0, min(255, v)))
    scenarios.append(("wide_512x128", w, h, vals, 6, 0.25))

    return scenarios


def main():
    outdir = sys.argv[1] if len(sys.argv) > 1 else os.path.join(REPO, "scratch")
    os.makedirs(outdir, exist_ok=True)
    ok = True
    ok &= cmd_identity(outdir)
    ok &= cmd_threads(outdir)
    for label, w, h, vals, niter, lam in make_scenarios():
        ok &= cmd_diff(outdir, niter, lam, h, w, vals, w, h, label)
    print("ALL PASS" if ok else "FAILURES PRESENT")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
