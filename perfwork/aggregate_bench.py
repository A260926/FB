#!/usr/bin/env python3
"""Aggregate CPU-work comparison: equal object-count mix of the five policies.
Times the full online path (fresh encoder per object), single-threaded."""
import os, sys, random, time

sys.path.insert(0, os.environ["ZFEC_BENCH_ROOT"])
import zfec
from zfec import easyfec

POLICIES = [(3, 10, 6000), (6, 9, 16000), (16, 48, 24000), (64, 160, 18000), (100, 255, 30000)]
rng = random.Random(11)
N = 300  # objects per policy


def measure():
    store_t = {}
    rebuild_t = {}
    ctor_t = {}
    for k, m, size in POLICIES:
        objs = [rng.randbytes(size) for _ in range(N)]
        t = time.perf_counter()
        for data in objs:
            easyfec.Encoder(k, m).encode(data)
        store_t[(k, m)] = time.perf_counter() - t

        bs = -(-size // k)
        prims = [rng.randbytes(bs) for _ in range(k)]
        t = time.perf_counter()
        for i in range(N):
            zfec.Encoder(k, m).encode(prims, [k + i % (m - k)])
        rebuild_t[(k, m)] = time.perf_counter() - t

        t = time.perf_counter()
        for _ in range(N * 4):
            zfec.Encoder(k, m)
        ctor_t[(k, m)] = (time.perf_counter() - t) / (N * 4)
    return store_t, rebuild_t, ctor_t


res = measure()
import json
out = os.environ.get("ZFEC_RESULT_FILE")
if out:
    with open(out, "w") as f:
        json.dump([{f"{k[0]}-{k[1]}": v for k, v in r.items()} for r in res], f)
else:
    store_t, rebuild_t, ctor_t = res
    print("policy     store_ms/obj  rebuild_ms/obj  ctor_us")
    for key in store_t:
        print("%4d-of-%-4d %11.4f  %13.4f  %8.3f" %
              (key[0], key[1], store_t[key] / N * 1e3, rebuild_t[key] / N * 1e3, ctor_t[key] * 1e6))
    print("TOTAL store s: %.4f  rebuild s: %.4f" %
          (sum(store_t.values()), sum(rebuild_t.values())))
