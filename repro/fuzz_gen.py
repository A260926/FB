#!/usr/bin/env python3 -I
"""Generate a broad set of corrupted SquashFS images for robustness fuzzing.

usage: fuzz_gen.py <good_image> <outdir>
Emits many mutated copies; each is independently run through unsquashfs.
"""
import os
import random
import struct
import sys

img, out = sys.argv[1], sys.argv[2]
data = open(img, "rb").read()
os.makedirs(out, exist_ok=True)
rng = random.Random(1234)
made = []


def save(name, b):
    p = os.path.join(out, name)
    with open(p, "wb") as f:
        f.write(b)
    made.append(p)


n = len(data)
# truncations at many points
for i, frac in enumerate([0.01, 0.05, 0.1, 0.25, 0.5, 0.75, 0.9, 0.99]):
    save(f"trunc{i}.sqfs", data[: max(4, int(n * frac))])

# byte flips at scattered offsets (avoid always killing only the magic)
for i in range(20):
    b = bytearray(data)
    off = rng.randrange(n)
    b[off] ^= 1 << rng.randrange(8)
    save(f"flip{i}.sqfs", b)

# zeroed regions
for i, off in enumerate([96, 128, 200, n // 4, n // 2, (3 * n) // 4]):
    if off < n:
        b = bytearray(data)
        length = min(64, n - off)
        for k in range(length):
            b[off + k] = 0
        save(f"zero{i}.sqfs", b)

# corrupted superblock count fields (fragments, inodes, no_ids, bytes_used)
SB = struct.Struct("<IIIIIHHHHHHQQQQQQQQ")
sb_cases = [(1, "inodes", 0xFFFFFFFF), (4, "fragments", 0xFFFFFFFF),
            (9, "noids", 65535), (11, "bytesused", 0x7FFFFFFFFFFFFFFF),
            (14, "dirstart", 0xFFFFFFFF), (16, "fragstart", 0xFFFFFFFF)]
for idx, name, val in sb_cases:
    vals = list(SB.unpack_from(data, 0))
    vals[idx] = val
    b = bytearray(data)
    SB.pack_into(b, 0, *vals)
    save(f"sb-{name}.sqfs", b)

# pure garbage and tiny files
save("garbage.sqfs", bytes(rng.randrange(256) for _ in range(4096)))
save("tiny.sqfs", b"hsqs" + b"\x00" * 100)
save("empty.sqfs", b"")
for i, sz in enumerate([1, 2, 8, 16, 32, 64, 95, 96]):
    save(f"min{i}.sqfs", data[:sz])

for p in made:
    print(p)
