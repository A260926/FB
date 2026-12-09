#!/usr/bin/env python3
"""Scoring-service smoke run: train a small multi-class model, then score traffic
the way the online service sends it and report throughput and consistency.

Run from the repository root after `make lib`:
    python3 python/examples/score_batches.py
"""
import os
import sys
import time

import numpy as np
from scipy import sparse

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from liblinear.liblinearutil import train, predict  # noqa: E402

rng = np.random.default_rng(2024)
N_FEAT, CLASSES = 300, [4, 1, 9, 2, 7, 5]


def batch(n, d, density=0.3):
    return rng.normal(size=(n, d)) * (rng.random((n, d)) < density)


W = rng.normal(size=(len(CLASSES), N_FEAT))
Xtr = batch(3000, N_FEAT)
ytr = np.asarray(CLASSES, float)[np.argmax(Xtr @ W.T + 0.5 * rng.normal(size=(3000, len(CLASSES))), axis=1)]
model = train(list(ytr), sparse.csr_matrix(Xtr), '-s 0 -B 1 -q')

# 1) nightly re-score: a column-store export (Fortran order) with a few newer columns
Xnight = np.asfortranarray(batch(4000, N_FEAT + 12))
t = time.perf_counter()
labels_night, _, probs = predict([], Xnight, model, '-b 1 -q')
dt = time.perf_counter() - t
print(f'nightly batch   : {len(labels_night)} rows in {dt:.3f}s  ({len(labels_night) / dt:,.0f} rows/s)')

# 2) online traffic: many tiny requests
reqs = [batch(4, N_FEAT) for _ in range(800)]
t = time.perf_counter()
for r in reqs:
    predict([], r, model, '-q')
dt = time.perf_counter() - t
print(f'online requests : {len(reqs)} calls x 4 rows in {dt:.3f}s  ({dt / len(reqs) * 1e6:,.0f} us/call)')

# 3) the same rows arriving through the streaming feature builder (sparse, arrival order)
dense_rows = Xnight[:500]
indptr, indices, data = [0], [], []
for row in dense_rows:
    cols = rng.permutation(np.nonzero(row)[0])  # features are emitted as they are computed
    indices.extend(cols)
    data.extend(row[cols])
    indptr.append(len(indices))
streamed = sparse.csr_matrix((data, indices, indptr), shape=dense_rows.shape)
labels_stream, _, _ = predict([], streamed, model, '-q')
labels_dense = labels_night[:500]
diff = sum(a != b for a, b in zip(labels_stream, labels_dense))
print(f'stream vs export: {diff} of 500 rows got a different label')
