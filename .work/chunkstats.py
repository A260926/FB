#!/usr/bin/env python3
import sys, struct, collections

def stats(path):
    d = open(path, "rb").read()
    w, h = struct.unpack(">II", d[4:12])
    ch, cs = d[12], d[13]
    end = len(d) - 8
    p = 14
    counts = collections.Counter()
    pixels = 0
    run_pixels = 0
    while p < end:
        b1 = d[p]; p += 1
        if b1 == 0xFE:
            counts["RGB"] += 1; p += 3; pixels += 1
        elif b1 == 0xFF:
            counts["RGBA"] += 1; p += 4; pixels += 1
        elif (b1 & 0xC0) == 0x80:
            counts["LUMA"] += 1; p += 1; pixels += 1
        elif (b1 & 0xC0) == 0xC0:
            k = b1 & 0x3F
            counts["RUN"] += 1; n = k + 1; pixels += n; run_pixels += n
        elif (b1 & 0xC0) == 0x40:
            counts["DIFF"] += 1; pixels += 1
        else:
            counts["INDEX"] += 1; pixels += 1
    print(f"{path}")
    print(f"  {w}x{h} ch={ch} size={len(d)} chunks={sum(counts.values())} pixels={pixels} target={w*h}")
    print(f"  chunk mix: {dict(counts)}")
    print(f"  run pixels={run_pixels}")

for p in sys.argv[1:]:
    stats(p)
