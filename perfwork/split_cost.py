#!/usr/bin/env python3
"""Split fec_new vs fec_encode cost; uses only the C extension directly."""
import os, sys, time, random

sys.path.insert(0, os.environ["ZFEC_BENCH_ROOT"])
import zfec

rng = random.Random(1)
POLICIES = [(3, 10, 6000), (6, 9, 16000), (16, 48, 24000), (64, 160, 18000), (100, 255, 30000)]

print("policy     ctor us    encode(all) us  rebuild1 us   encode/object total us")
for k, m, size in POLICIES:
    bs = -(-size // k)
    prims = [rng.randbytes(bs) for _ in range(k)]
    n = 2000

    # construction only
    t = time.perf_counter()
    for _ in range(n):
        e = zfec.Encoder(k, m)
    ctor = (time.perf_counter() - t) / n * 1e6

    e = zfec.Encoder(k, m)
    # full encode, reusing encoder
    t = time.perf_counter()
    for _ in range(n):
        out = e.encode(prims)
    enc_all = (time.perf_counter() - t) / n * 1e6

    # one check share
    t = time.perf_counter()
    for i in range(n):
        e.encode(prims, [k + i % (m - k)])
    enc_one = (time.perf_counter() - t) / n * 1e6

    # whole per-object path as used online
    t = time.perf_counter()
    for _ in range(n):
        zfec.Encoder(k, m).encode(prims)
    total = (time.perf_counter() - t) / n * 1e6

    print("%3d-of-%-3d %9.2f  %13.2f  %11.2f  %16.2f" % (k, m, ctor, enc_all, enc_one, total))
