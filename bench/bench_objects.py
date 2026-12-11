#!/usr/bin/env python3
"""Object-store style load: every object gets its own encoder for its storage
policy, and a lost check share is rebuilt from the primary shares.

Run from the source tree after building the extension in place.
"""
import os, sys, random, time

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import zfec
from zfec import easyfec

POLICIES = [(3, 10, 6000), (6, 9, 16000), (16, 48, 24000), (64, 160, 18000), (100, 255, 30000)]
rng = random.Random(7)


def store(k, m, size, count):
    objs = [rng.randbytes(size) for _ in range(count)]
    t = time.perf_counter()
    for data in objs:
        shares = easyfec.Encoder(k, m).encode(data)
    dt = time.perf_counter() - t
    assert len(shares) == m
    return size * count / dt / 1e6, dt / count * 1e3


def rebuild(k, m, size, count):
    bs = -(-size // k)
    prims = [rng.randbytes(bs) for _ in range(k)]
    t = time.perf_counter()
    for i in range(count):
        zfec.Encoder(k, m).encode(prims, [k + i % (m - k)])
    return (time.perf_counter() - t) / count * 1e3


def roundtrip(k, m, size):
    data = rng.randbytes(size)
    shares = easyfec.Encoder(k, m).encode(data)
    pick = rng.sample(range(m), k)
    pad = len(shares[0]) * k - size
    return easyfec.Decoder(k, m).decode([shares[i] for i in pick], pick, pad) == data


print("policy     object   store MB/s   ms/object   rebuild one share ms")
for k, m, size in POLICIES:
    count = max(20, 6000000 // (size * (m - k) // k + 1))
    mbs, ms = store(k, m, size, count)
    rb = rebuild(k, m, size, max(20, count // 2))
    print("%3d-of-%-3d %7d   %10.1f   %9.3f   %10.3f" % (k, m, size, mbs, ms, rb))
ok = all(roundtrip(k, m, size + 13) for k, m, size in POLICIES)
print("roundtrip  " + ("ok" if ok else "FAILED"))
