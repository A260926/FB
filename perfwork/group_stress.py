#!/usr/bin/env python3
"""Stress the grouped encode path: every requested-block count and many
orderings/subset shapes, each output compared to the full-encode reference."""
import os, sys, random

sys.path.insert(0, os.environ["ZFEC_BENCH_ROOT"])
import zfec

rng = random.Random(99)
for k, m, bs in [(16, 48, 1500), (64, 160, 282), (100, 255, 300), (17, 21, 333), (255, 256, 64)]:
    prims = [rng.randbytes(bs) for _ in range(k)]
    e = zfec.Encoder(k, m)
    ref = e.encode(prims)
    check = list(range(k, m))
    counts = list(range(1, min(m - k, 12) + 1)) + [m - k]
    for cnt in counts:
        for trial in range(8):
            sub = rng.sample(check, cnt) if cnt < len(check) else check[:]
            rng.shuffle(sub)
            out = e.encode(prims, tuple(sub))
            assert len(out) == cnt
            for got, idx in zip(out, sub):
                assert got == ref[idx], (k, m, cnt, idx)
            # immutability: ref untouched
            assert ref == e.encode(prims)
    print("ok", k, m)
print("GROUP-PATH STRESS OK")
