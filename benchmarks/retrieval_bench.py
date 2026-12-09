#!/usr/bin/env python3
"""Throughput check for the histogram re-ranking stage.

Re-ranks candidate images against a query with pyemd.emd, using two kinds of
descriptors that the retrieval service produces:

* chroma histograms on a 16x16 grid (256 bins, only a few dozen populated);
* texture histograms on an 8x8 grid (64 bins, fully populated).

Run from the repository root after building the extension in place.
"""
import os
import sys
import time

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src"))

from pyemd import emd  # noqa: E402


def grid_distance(side):
    yx = np.array([(i // side, i % side) for i in range(side * side)], dtype=np.float64)
    diff = yx[:, None, :] - yx[None, :, :]
    return np.sqrt((diff ** 2).sum(axis=-1))


def sparse_histograms(rng, count, bins, populated):
    out = []
    for _ in range(count):
        h = np.zeros(bins)
        idx = rng.choice(bins, populated, replace=False)
        h[idx] = rng.random(populated)
        out.append(h / h.sum())
    return out


def dense_histograms(rng, count, bins):
    out = []
    for _ in range(count):
        h = rng.random(bins) + 0.05
        out.append(h / h.sum())
    return out


def rerank(name, query, candidates, dist):
    start = time.perf_counter()
    scores = [emd(query, c, dist) for c in candidates]
    elapsed = time.perf_counter() - start
    best = int(np.argmin(scores))
    per_call = elapsed / len(candidates) * 1e3
    print(f"{name:<8} bins={dist.shape[0]:<4} candidates={len(candidates):<4} "
          f"best={best:<4} score={scores[best]:.6f} {per_call:8.3f} ms/pair")


def main():
    rng = np.random.default_rng(7)
    chroma = sparse_histograms(rng, 61, 256, 32)
    rerank("chroma", chroma[0], chroma[1:], grid_distance(16))
    texture = dense_histograms(rng, 41, 64)
    rerank("texture", texture[0], texture[1:], grid_distance(8))


if __name__ == "__main__":
    main()
