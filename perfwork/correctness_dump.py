#!/usr/bin/env python3
"""Dump deterministic hashes of encode/decode results for the package under
ZFEC_BENCH_ROOT. Run for two builds and diff the output."""
import os, sys, hashlib, random, threading

sys.path.insert(0, os.environ["ZFEC_BENCH_ROOT"])
import zfec
from zfec import easyfec

rng = random.Random(1234)
h = hashlib.sha256()


def note(b):
    h.update(b)


pairs = set()
# boundary-heavy enumeration
for m in list(range(1, 33)) + [63, 64, 65, 127, 128, 129, 200, 254, 255, 256]:
    for k in range(1, m + 1):
        pairs.add((k, m))
# random wide-codes
while len(pairs) < 1500:
    m = rng.randrange(1, 257)
    k = rng.randrange(1, m + 1)
    pairs.add((k, m))

SIZES = [0, 1, 7, 15, 16, 17, 31, 63, 64, 65, 100, 300, 8192]

ncase = 0
for k, m in sorted(pairs):
    for sz in SIZES:
        bs = sz  # primary block length directly
        prims = [rng.randbytes(bs) for _ in range(k)]
        e = zfec.Encoder(k, m)
        # full encode
        all_shares = e.encode(prims)
        assert isinstance(all_shares, list)
        assert all(isinstance(s, bytes) for s in all_shares)
        for s in all_shares:
            note(s)
        # primary blocks must be returned as the same objects (documented behavior)
        for i in range(k):
            assert all_shares[i] is prims[i]
        # subsets: primary-only, check-only, mixed, reversed, duplicates
        if m - k > 0:
            check_ids = list(range(k, m))
            subsets = [
                check_ids[:1],
                list(reversed(check_ids)),
                check_ids[:: max(1, (m - k) // 3)][: 4],
                [k, k] if m - k >= 1 else None,
                (list(range(min(k, 2))) + check_ids[:2]),
            ]
            for sub in subsets:
                if sub is None:
                    continue
                out = e.encode(prims, tuple(sub))
                assert len(out) == len(sub)
                for s in out:
                    note(s)
                # each check output must equal the corresponding full-encode share
                for s, idx in zip(out, sub):
                    assert s == all_shares[idx], (k, m, sz, idx)
        # decode from arbitrary k shares, arbitrary order (primary+check mixed)
        pick = rng.sample(range(m), k)
        rng.shuffle(pick)
        blocks = [all_shares[i] for i in pick]
        d = zfec.Decoder(k, m)
        dec = d.decode(blocks, pick)
        assert len(dec) == k
        # recovered content equals the original primary blocks by position
        for i in range(k):
            note(dec[i])
            assert dec[i] == prims[i], (k, m, sz, i, pick)
        ncase += 1

# easyfec layer with padding
for k, m in [(1, 1), (3, 10), (6, 9), (16, 48), (64, 160), (100, 255), (255, 256), (256, 256)]:
    for extra in range(0, 5):
        data = rng.randbytes(300 + extra)
        shares = easyfec.Encoder(k, m).encode(data)
        pad = len(shares[0]) * k - len(data)
        pick = rng.sample(range(m), k)
        back = easyfec.Decoder(k, m).decode([shares[i] for i in pick], pick, pad)
        assert back == data
        for s in shares:
            note(s)
        note(back)
        ncase += 1

# thread safety: concurrent encoder creation + encoding, results match reference
k, m, bs = 100, 255, 300
prims = [rng.randbytes(bs) for _ in range(k)]
ref = zfec.Encoder(k, m).encode(prims)
errors = []


def worker(tid):
    try:
        for _ in range(200):
            e = zfec.Encoder(k, m)
            out = e.encode(prims)
            if out != ref:
                errors.append(("mismatch", tid))
            # single check share rebuild
            one = e.encode(prims, [k + (tid % (m - k))])
            if one[0] != ref[k + (tid % (m - k))]:
                errors.append(("rebuild", tid))
    except Exception as exc:  # pragma: no cover
        errors.append((repr(exc), tid))


threads = [threading.Thread(target=worker, args=(i,)) for i in range(16)]
for t in threads:
    t.start()
for t in threads:
    t.join()
assert not errors, errors[:5]

# result immutability across later calls
saved = zfec.Encoder(7, 11).encode([b"abcdefgh"] * 7)
for _ in range(1000):
    zfec.Encoder(7, 11).encode([b"zyxwvuts"] * 7)
again = zfec.Encoder(7, 11).encode([b"abcdefgh"] * 7)
assert saved == again

print("cases:", ncase)
print("digest:", h.hexdigest())
print("OK")
