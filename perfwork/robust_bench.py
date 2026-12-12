#!/usr/bin/env python3
"""Robust aggregate: many repetitions, report min/median ratios (single
thread, so wall time == CPU work). Equal object-count policy mix."""
import os, sys, random, time, statistics

sys.path.insert(0, os.environ["ZFEC_BENCH_ROOT"])
import zfec
from zfec import easyfec

POLICIES = [(3, 10, 6000), (6, 9, 16000), (16, 48, 24000), (64, 160, 18000), (100, 255, 30000)]
rng = random.Random(11)
N = 250
REPS = 12

# prebuild per-policy inputs once
plan = []
for k, m, size in POLICIES:
    objs = [rng.randbytes(size) for _ in range(N)]
    bs = -(-size // k)
    prims = [rng.randbytes(bs) for _ in range(k)]
    plan.append((k, m, objs, prims))


def one_pass():
    store = 0.0
    rebuild = 0.0
    for k, m, objs, prims in plan:
        t = time.perf_counter()
        for data in objs:
            easyfec.Encoder(k, m).encode(data)
        store += time.perf_counter() - t
        t = time.perf_counter()
        for i in range(N):
            zfec.Encoder(k, m).encode(prims, [k + i % (m - k)])
        rebuild += time.perf_counter() - t
    return store, rebuild


stores, rebuilds = [], []
for _ in range(REPS):
    s, r = one_pass()
    stores.append(s)
    rebuilds.append(r)

print("store   min=%.4f median=%.4f max=%.4f" % (min(stores), statistics.median(stores), max(stores)))
print("rebuild min=%.4f median=%.4f max=%.4f" % (min(rebuilds), statistics.median(rebuilds), max(rebuilds)))
