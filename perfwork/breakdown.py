#!/usr/bin/env python3
"""Break the store path into ctor / easyfec chunking / C encode."""
import os, sys, random, time

sys.path.insert(0, os.environ["ZFEC_BENCH_ROOT"])
import zfec
from zfec import easyfec

POLICIES = [(3, 10, 6000), (6, 9, 16000), (16, 48, 24000), (64, 160, 18000), (100, 255, 30000)]
rng = random.Random(5)
N = 400

def div_ceil(n, d):
    return (n // d) + (n % d != 0)

print("policy     total_us  ctor_us  chunk_us  cencode_us  other_us")
for k, m, size in POLICIES:
    data = rng.randbytes(size)
    cs = div_ceil(size, k)

    # whole easyfec path
    t = time.perf_counter()
    for _ in range(N):
        easyfec.Encoder(k, m).encode(data)
    total = (time.perf_counter() - t) / N

    # ctor only
    t = time.perf_counter()
    for _ in range(N):
        e = zfec.Encoder(k, m)
    ctor = (time.perf_counter() - t) / N

    # chunking only (the easyfec list comp), no encoder
    t = time.perf_counter()
    for _ in range(N):
        l = [data[i*cs:(i+1)*cs] + b"\x00" * min(cs, (((i+1)*cs)-len(data))) for i in range(k)]
    chunk = (time.perf_counter() - t) / N

    # C encode only on prebuilt blocks, reused encoder
    l = [data[i*cs:(i+1)*cs] + b"\x00" * min(cs, (((i+1)*cs)-len(data))) for i in range(k)]
    e = zfec.Encoder(k, m)
    t = time.perf_counter()
    for _ in range(N):
        e.encode(l)
    cenc = (time.perf_counter() - t) / N

    print("%3d-of-%-4d %8.2f  %7.3f  %8.2f  %10.2f  %9.2f" %
          (k, m, total*1e6, ctor*1e6, chunk*1e6, cenc*1e6, (total-ctor-chunk-cenc)*1e6))
