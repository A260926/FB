#!/usr/bin/env python3
"""Short cell-by-cell reference for the Mesh2D explicit-contour model.

This is an independent, deliberately literal implementation of the
specification used by task/drum_demo.cpp:

  * node grid is [0,W-1] x [0,H-1] (W = NX-1, H = NY-1);
  * active mask decides which cells are junctions; holes have no state
    that is ever read;
  * v = 0.5 * sum of the four incoming waves;
  * out[d] = v - in[d];
  * an active neighbour in direction d exchanges out with the neighbour's
    opposite channel for the next beat (one-beat delay via buffer swap);
  * a missing neighbour feeds out into an independent OnePole with
    pole=0.05 and gain=r[d]; its output is next beat's in[d];
  * replacing the contour migrates waves/filter state by endpoint identity
    exactly as the C++ implementation does.

The script regenerates the `ref_*.csv` traces that task/compare.py checks
against the C++ build.  Pure standard library, Python 3.
"""
import csv
import math
import os
import sys

POLE = 0.05
B0 = 1.0 - POLE          # OnePole::setPole(0.05) -> b_[0]
A1 = -POLE               # OnePole::setPole(0.05) -> a_[1]
NEG_X, POS_X, NEG_Y, POS_Y = 0, 1, 2, 3
DX = (-1, +1, 0, 0)
DY = (0, 0, -1, +1)
OPP = {NEG_X: POS_X, POS_X: NEG_X, NEG_Y: POS_Y, POS_Y: NEG_Y}
R = 0.99
W = H = 11


def rect():
    mask = [1] * (W * H)
    refl = [R] * (4 * W * H)
    return mask, refl


def l_shape():
    mask = [1 if (x <= 5 or y <= 5) else 0
            for y in range(H) for x in range(W)]
    return mask, [R] * (4 * W * H)


def hole(x0=4, y0=4, sx=3, sy=3):
    mask, refl = rect()
    for y in range(y0, y0 + sy):
        for x in range(x0, x0 + sx):
            mask[y * W + x] = 0
    return mask, refl


def barrier(bx=5):
    mask, refl = rect()
    for y in range(H):
        mask[y * W + bx] = 0
    return mask, refl


def chamfer():
    mask, refl = rect()
    for y in range(H):
        for x in range(W):
            if x + y >= 18:
                mask[y * W + x] = 0
    return mask, refl


class RefMesh:
    def __init__(self, mask, refl):
        self.W, self.H = W, H
        self.enabled = False
        self.set_contour(mask, refl)

    def _neighbors(self, mask):
        nb = [-1] * (4 * W * H)
        for y in range(H):
            for x in range(W):
                i = y * W + x
                if not mask[i]:
                    continue
                for d in range(4):
                    nx, ny = x + DX[d], y + DY[d]
                    if 0 <= nx < W and 0 <= ny < H and mask[ny * W + nx]:
                        nb[i * 4 + d] = ny * W + nx
        return nb

    def set_contour(self, mask, refl):
        """Atomic-ish install with endpoint-identity migration."""
        old = None
        if self.enabled:
            old = dict(active=self.active, inn=self.inn, vel=self.vel,
                       nb=self.nb, fz=self.fz)
        self.active = [1 if m else 0 for m in mask]
        self.refl = list(refl)
        self.nb = self._neighbors(self.active)
        n = W * H
        self.vel = [0.0] * n
        new_in = [0.0] * (4 * n)
        self.fz = [0.0] * (4 * n)  # OnePole output delay state per port

        for y in range(H):
            for x in range(W):
                i = y * W + x
                if not self.active[i]:
                    continue
                if old is not None and old["active"][i]:
                    self.vel[i] = old["vel"][i]
                for d in range(4):
                    k = i * 4 + d
                    new_conn = self.nb[k] >= 0
                    kept = False
                    if old is not None and old["active"][i]:
                        old_conn = old["nb"][k] >= 0
                        kept = (old_conn == new_conn)
                    if kept:
                        new_in[k] = old["inn"][k]
                        if not new_conn:
                            self.fz[k] = old["fz"][k]  # keep filter state
                        # internal ports: filter stays zero
                    # else: new/changed port -> wave and filter state stay 0
        self.inn = new_in
        self.nxt = [0.0] * (4 * n)
        self.enabled = True

    def strike(self, x, y, amp=1.0):
        i = y * W + x
        if not (0 <= x < W and 0 <= y < H) or not self.active[i]:
            return  # hole / outside: no excitation
        b = i * 4
        self.inn[b + NEG_X] += amp
        self.inn[b + NEG_Y] += amp

    def tick(self):
        n = W * H
        nxt = [0.0] * (4 * n)
        for y in range(H):
            for x in range(W):
                i = y * W + x
                if not self.active[i]:
                    self.vel[i] = 0.0
                    continue
                b = i * 4
                i0, i1 = self.inn[b + 0], self.inn[b + 1]
                i2, i3 = self.inn[b + 2], self.inn[b + 3]
                v = (i0 + i1 + i2 + i3) * 0.5
                self.vel[i] = v
                for d in range(4):
                    out = v - self.inn[b + d]
                    k = b + d
                    j = self.nb[k]
                    if j >= 0:
                        nxt[j * 4 + OPP[d]] = out
                    else:
                        r = self.refl[k]
                        # Exact mirror of stk::OnePole::tick with pole .05:
                        #   yf = b0*(gain*in) - a1*outputs[1]
                        z = self.fz[k]
                        yf = B0 * (r * out) - A1 * z
                        self.fz[k] = yf
                        nxt[k] = yf
        self.inn = nxt

    def sample(self, x, y):
        if not (0 <= x < W and 0 <= y < H):
            return 0.0
        i = y * W + x
        return self.vel[i] if self.active[i] else 0.0


def run_pair(mask, refl, sx, sy, px, py, qx, qy, T, mesh=None,
             strike=True, k_edit=None, edit_contour=None):
    m = mesh if mesh is not None else RefMesh(mask, refl)
    if strike and mesh is None:
        m.strike(sx, sy, 1.0)
    a, b = [], []
    for t in range(1, T + 1):
        if k_edit is not None and t == k_edit + 1 and edit_contour is not None:
            m.set_contour(*edit_contour)
        m.tick()
        a.append(m.sample(px, py))
        b.append(m.sample(qx, qy))
    return a, b


def write2(path, h1, h2, a, b):
    with open(path, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["t", h1, h2])
        for i, (va, vb) in enumerate(zip(a, b), 1):
            w.writerow([i, f"{va:.17g}", f"{vb:.17g}"])


def write_grid(path, mask, refl, T=24):
    m = RefMesh(mask, refl)
    m.strike(1, 5, 1.0)
    with open(path, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["t", "x", "y", "v"])
        for t in range(1, T + 1):
            m.tick()
            for y in range(H):
                for x in range(W):
                    w.writerow([t, x, y, f"{m.sample(x, y):.17g}"])


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "task/out"
    os.makedirs(out, exist_ok=True)

    lm, lr = l_shape()
    a, b = run_pair(lm, lr, 2, 8, 2, 9, 9, 2, 8192)
    write2(os.path.join(out, "ref_l_shape.csv"),
          "probe_near_2_9", "probe_far_9_2", a, b)

    hm, hr = hole()
    a, b = run_pair(hm, hr, 1, 5, 2, 5, 9, 5, 8192)
    write2(os.path.join(out, "ref_hole.csv"),
          "probe_srcSide_2_5", "probe_farSide_9_5", a, b)

    rm, rr = rect()
    a, b = run_pair(rm, rr, 1, 5, 2, 5, 9, 5, 8192)
    write2(os.path.join(out, "ref_rect_holepts.csv"),
          "probe_2_5", "probe_9_5", a, b)

    bm, br = barrier()
    a, b = run_pair(bm, br, 2, 5, 2, 5, 8, 5, 4096)
    write2(os.path.join(out, "ref_barrier.csv"),
          "left_island_2_5", "right_island_8_5", a, b)

    # Parity baseline (rectangle, strike (2,2), probes (8,8),(3,3)).
    a, b = run_pair(rm, rr, 2, 2, 8, 8, 3, 3, 520)
    write2(os.path.join(out, "ref_parity_base.csv"),
          "p_8_8", "p_3_3", a, b)

    # Identical re-install at K=2 (even) and K=3 (odd).
    for k in (2, 3):
        m = RefMesh(rm, rr)
        m.strike(2, 2, 1.0)
        a, b = [], []
        for t in range(1, 521):
            if t == k + 1:
                m.set_contour(rm, rr)
            m.tick()
            a.append(m.sample(8, 8))
            b.append(m.sample(3, 3))
        write2(os.path.join(out, f"ref_parity_same_k{k}.csv"),
              "p_8_8", "p_3_3", a, b)

    # Topology edit rect -> chamfer at K=2 / K=3.
    cm, cr = chamfer()
    for k in (2, 3):
        m = RefMesh(rm, rr)
        m.strike(2, 2, 1.0)
        a, b = [], []
        for t in range(1, 521):
            if t == k + 1:
                m.set_contour(cm, cr)
            m.tick()
            a.append(m.sample(8, 8))
            b.append(m.sample(3, 3))
        write2(os.path.join(out, f"ref_parity_chamfer_k{k}.csv"),
              "p_8_8", "p_3_3", a, b)

    # Topology edit rect -> full barrier column after energy is present.
    bm2, br2 = barrier()
    m = RefMesh(rm, rr)
    m.strike(2, 2, 1.0)
    a, b = [], []
    for t in range(1, 521):
        if t == 121:  # K=120 ticks already run
            m.set_contour(bm2, br2)
        m.tick()
        a.append(m.sample(8, 8))
        b.append(m.sample(3, 3))
    write2(os.path.join(out, "ref_parity_barrier_k120.csv"),
          "p_8_8", "p_3_3", a, b)

    write_grid(os.path.join(out, "ref_grid.csv"), hm, hr)
    print("ref_mesh: wrote reference traces to", out)


if __name__ == "__main__":
    main()
