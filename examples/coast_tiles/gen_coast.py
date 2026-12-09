#!/usr/bin/env python3
"""Generate a synthetic coastline dataset that straddles the antimeridian.

usage: gen_coast.py <features.txt> <requests.txt> [seed] [coast_levels] [n_small]

Feature lines (lon/lat degrees):
  pt <id> <lon> <lat>
  ln <id> <n> <lon lat>*n
  pg <id> <nrings> (<n> <lon lat>*n)*nrings
Request lines: <z> <x> <y>
"""
import math
import random
import sys


def coastline(rng, cx, cy, rx, ry, levels):
    n0 = 64
    pts = [(cx + rx * math.cos(2 * math.pi * i / n0), cy + ry * math.sin(2 * math.pi * i / n0))
           for i in range(n0)]
    amp = 0.18 * min(rx, ry)
    for _ in range(levels):
        out = []
        m = len(pts)
        for i in range(m):
            ax, ay = pts[i]
            bx, by = pts[(i + 1) % m]
            dx, dy = bx - ax, by - ay
            d = math.hypot(dx, dy) or 1e-12
            off = rng.uniform(-1.0, 1.0) * amp * (d / (2 * math.pi * min(rx, ry) / n0))
            out.append((ax, ay))
            out.append(((ax + bx) / 2 - dy / d * off, (ay + by) / 2 + dx / d * off))
        pts = out
        amp *= 0.55
    pts.append(pts[0])
    return pts


def blob(rng, cx, cy, r, n):
    ring = []
    for i in range(n):
        a = 2 * math.pi * i / n
        rr = r * rng.uniform(0.6, 1.0)
        ring.append((cx + rr * math.cos(a), cy + 0.6 * rr * math.sin(a)))
    ring.append(ring[0])
    return ring


def fmt(pts):
    return " ".join("%.7f %.7f" % p for p in pts)


def lonlat_to_tile(lon, lat, z):
    if lon >= 180:
        lon -= 360
    n = 1 << z
    x = int((lon + 180.0) / 360.0 * n)
    s = math.sin(math.radians(lat))
    y = int((0.5 - 0.25 * math.log((1 + s) / (1 - s)) / math.pi) * n)
    return min(max(x, 0), n - 1), min(max(y, 0), n - 1)


def main():
    out_f, out_r = sys.argv[1], sys.argv[2]
    seed = int(sys.argv[3]) if len(sys.argv) > 3 else 7
    levels = int(sys.argv[4]) if len(sys.argv) > 4 else 12
    n_small = int(sys.argv[5]) if len(sys.argv) > 5 else 6000
    rng = random.Random(seed)
    cx, cy = 179.0 + rng.uniform(-0.6, 0.6), 64.0 + rng.uniform(-1.0, 1.0)
    coast = coastline(rng, cx, cy, 7.5, 3.2, levels)
    fid = 1
    with open(out_f, "w") as f:
        f.write("pg %d 1 %d %s\n" % (fid, len(coast), fmt(coast)))
        fid += 1
        for k in range(n_small):
            px, py = rng.choice(coast)
            px += rng.gauss(0, 1.2)
            py += rng.gauss(0, 0.6)
            kind = k % 4
            if kind == 0:
                f.write("pt %d %.7f %.7f\n" % (fid, px, py))
            elif kind == 1:
                n = rng.randint(4, 40)
                line = [(px + 0.002 * i + rng.uniform(-0.001, 0.001), py + rng.uniform(-0.002, 0.002))
                        for i in range(n)]
                f.write("ln %d %d %s\n" % (fid, n, fmt(line)))
            else:
                ring = blob(rng, px, py, rng.uniform(0.002, 0.03), rng.randint(8, 48))
                f.write("pg %d 1 %d %s\n" % (fid, len(ring), fmt(ring)))
            fid += 1
    reqs = []
    for i in range(160):
        lon, lat = coast[rng.randrange(len(coast) - 1)]
        z = 14 if i % 4 else rng.choice([9, 11, 12, 13])
        x, y = lonlat_to_tile(lon, lat, z)
        reqs.append((z, x, y))
    with open(out_r, "w") as f:
        for z, x, y in reqs:
            f.write("%d %d %d\n" % (z, x, y))


if __name__ == "__main__":
    main()
