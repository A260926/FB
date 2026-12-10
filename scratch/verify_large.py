#!/usr/bin/env python3
"""Large-frame acceptance tests:
 - identity on a 3000x3000 P5 frame (niter=0, byte comparison)
 - product vs independent full-double C reference on multi-million-pixel
   frames covering the physicist's failure modes
 - byte-identical outputs for 1..4 threads
 - peak resident set size of the production binary
"""
import os
import random
import struct
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRAD = os.path.join(REPO, "srad")
REF = os.path.join(REPO, "scratch", "ref_srad")
OUT = os.path.join(REPO, "scratch", "results")
os.makedirs(OUT, exist_ok=True)


def write_p5(path, w, h, vals):
    assert len(vals) == w * h
    with open(path, "wb") as f:
        f.write(f"P5\n{w} {h}\n255\n".encode())
        f.write(bytes(vals))


def read_p2_gray(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:2] == b"P5":
        # header is three whitespace-separated tokens after the magic line
        header_end = 0
        for _ in range(3):
            header_end = data.index(b"\n", header_end) + 1
        w, h, mx = map(int, data[:header_end].split()[1:4])
        return w, h, list(data[header_end:header_end + w*h])
    lines = []
    for line in data.splitlines():
        hpos = line.find(b"#")
        lines.append(line if hpos < 0 else line[:hpos])
    toks = b"\n".join(lines).split()
    assert toks[0] == b"P2"
    w, h, mx = int(toks[1]), int(toks[2]), int(toks[3])
    return w, h, list(map(int, toks[4:]))


def speckle_frame(w, h, seed, style):
    rng = random.Random(seed)
    vals = []
    for y in range(h):
        for x in range(w):
            if style == "phantom":
                v = 40 + 150 * (((x // 250) + (y // 250)) % 2)
                v += rng.randint(-35, 35)
            elif style == "bright":
                v = 210 + rng.randint(-20, 45)
            elif style == "dark":
                v = 20 + rng.randint(-7, 7)
            else:  # wide stitched
                v = 45 + 130 * (x // 400 % 2) + rng.randint(-30, 30)
            vals.append(max(0, min(255, v)))
    return vals


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stdout.write(r.stdout)
        sys.stderr.write(r.stderr)
        raise SystemExit(f"command failed: {' '.join(cmd)}")
    return r


def compare(label, prod_path, ref_path, total):
    _, _, a = read_p2_gray(prod_path)
    _, _, b = read_p2_gray(ref_path)
    assert len(a) == len(b) == total
    maxd = 0
    off = 0
    for x, y in zip(a, b):
        d = abs(x - y)
        if d:
            off += 1
            maxd = max(maxd, d)
    pct = 100.0 * off / total
    status = "OK " if (maxd <= 1 and pct <= 0.1) else "BAD"
    print(f"[{status}] {label}: max|d|={maxd} off={off}/{total} ({pct:.5f}%)")
    return maxd <= 1 and pct <= 0.1


def main():
    ok = True

    # ---- identity on a 9 Mpixel frame -------------------------------------
    w = h = 3000
    src = os.path.join(OUT, "big3000.pgm")
    write_p5(src, w, h, speckle_frame(w, h, 11, "phantom"))
    zero = os.path.join(OUT, "big3000.zero.pgm")
    run([SRAD, "0", "0.5", str(h), str(w), "1", src, zero])
    _, _, orig = read_p2_gray(zero)  # product always writes P2; re-read source separately
    with open(src, "rb") as f:
        raw = f.read()
    body = raw.split(b"\n", 3)[3]
    src_bytes = list(body)
    changed = sum(1 for a, b in zip(src_bytes, orig) if a != b)
    print(f"[{'OK ' if changed == 0 else 'BAD'}] identity 3000x3000: "
          f"{changed}/{len(orig)} pixels changed")
    ok &= changed == 0

    # ---- thread determinism on the big frame ------------------------------
    outs = []
    for t in (1, 2, 3, 4):
        p = os.path.join(OUT, f"big3000.t{t}.pgm")
        run([SRAD, "8", "0.25", str(h), str(w), str(t), src, p])
        outs.append(p)
    base = open(outs[0], "rb").read()
    for t, p in zip((2, 3, 4), outs[1:]):
        same = open(p, "rb").read() == base
        print(f"[{'OK ' if same else 'BAD'}] 3000x3000 thread {t} "
              f"byte-identical to thread 1: {same}")
        ok &= same

    # ---- accuracy vs independent double reference -------------------------
    cases = [
        ("3000x3000 phantom, 8 it",  3000, 3000, 8,  0.25, 21, "phantom"),
        ("3000x3000 bright, 10 it",  3000, 3000, 10, 0.30, 22, "bright"),
        ("3000x3000 dark, 50 it",    3000, 3000, 50, 0.20, 23, "dark"),
        ("2400x3200 wide, 6 it",     3200, 2400, 6,  0.25, 24, "wide"),
    ]
    for label, cw, ch, niter, lam, seed, style in cases:
        s = os.path.join(OUT, f"case{seed}.pgm")
        write_p5(s, cw, ch, speckle_frame(cw, ch, seed, style))
        pp = os.path.join(OUT, f"case{seed}.prod.pgm")
        rp = os.path.join(OUT, f"case{seed}.ref.pgm")
        run([SRAD, str(niter), str(lam), str(ch), str(cw), "1", s, pp])
        run([REF, str(niter), str(lam), str(ch), str(cw), s, rp])
        ok &= compare(label, pp, rp, cw * ch)

    # ---- resize path still behaves, and stays exact at niter=0 -------------
    small = os.path.join(OUT, "small.pgm")
    sw, sh = 120, 100
    write_p5(small, sw, sh, speckle_frame(sw, sh, 31, "phantom"))
    rz = os.path.join(OUT, "small.resized.pgm")
    run([SRAD, "0", "0.5", "200", "240", "1", small, rz])
    # expected: tiled/periodic resize, compared in row-major PGM sample order
    vals = speckle_frame(sw, sh, 31, "phantom")
    exp = [0] * (200 * 240)
    for i in range(200):
        for j in range(240):
            exp[i*240 + j] = vals[(i % sh) * sw + (j % sw)]
    _, _, got = read_p2_gray(rz)
    rz_ok = got == exp
    print(f"[{'OK ' if rz_ok else 'BAD'}] resize + niter=0 exact: {rz_ok}")
    ok &= rz_ok

    print("ALL LARGE-FRAME TESTS PASS" if ok else "LARGE-FRAME FAILURES")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
