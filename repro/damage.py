#!/usr/bin/env python3
"""Write a few damaged copies of a SquashFS 4.0 image for error-path checks.

usage: damage.py <image> <outdir>
"""
import os, struct, sys

SB = struct.Struct("<IIIIIHHHHHHQQQQQQQQ")
img, out = sys.argv[1], sys.argv[2]
base = bytearray(open(img, "rb").read())
v = list(SB.unpack_from(base, 0))
os.makedirs(out, exist_ok=True)


def save(name, b):
    open(os.path.join(out, name), "wb").write(b)
    print(os.path.join(out, name))


save("truncated.sqfs", base[: len(base) // 2])

# superblock says there are many more fragments than the table holds
# (no export table in the source image, so the id index points at the end
# of the fragment index)
idx0 = struct.unpack_from("<Q", base, v[13])[0]
k = 1 << 21
ilen = ((k * 16 + 8191) // 8192) * 8
if v[18] == 0xFFFFFFFFFFFFFFFF and ilen < idx0:
    b = bytearray(base); w = list(v)
    w[4] = k; w[1] = max(w[1], k); w[17] = idx0 - ilen
    SB.pack_into(b, 0, *w)
    save("fragcount.sqfs", b)
