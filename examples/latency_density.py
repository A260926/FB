"""
Weighted latency density for the alerting job.

The same batch of request latencies (weighted by order amount) is exported
by different services in different units, and some services ship absolute
event timestamps instead of durations. The density feeding the alert
threshold should not depend on which unit the batch happened to arrive in.

Run after building the extension:  python examples/latency_density.py
"""
import os
import sys
import time
import tracemalloc
import warnings

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from KDEpy import FFTKDE  # noqa: E402

warnings.simplefilter("ignore")

rng = np.random.default_rng(7)
n = 300_000
n_hit = int(n * 0.75)  # cache hits are fast, misses go to the backend
lat_ms = np.abs(np.concatenate([rng.gamma(2.0, 4.0, n_hit), rng.normal(150.0, 18.0, n - n_hit)]))
amount = rng.pareto(1.8, n) + 0.05

units = [("ms", 1.0, 0.0), ("s", 1e-3, 0.0), ("us", 1e3, 0.0), ("epoch_s", 1e-3, 1.7e9)]

print(f"{'unit':>8} {'mass':>10} {'mode_ms':>10} {'peak_MB':>9} {'eval_ms':>8}")
for name, scale, offset in units:
    data = lat_ms * scale + offset
    try:
        kde = FFTKDE(kernel="gaussian", bw=0.6 * scale).fit(data, weights=amount)
        tracemalloc.start()
        t0 = time.perf_counter()
        x, y = kde.evaluate(2048)
        dt = (time.perf_counter() - t0) * 1e3
        _, peak = tracemalloc.get_traced_memory()
        tracemalloc.stop()
        mass = np.sum(y) * (x[1] - x[0])
        mode_ms = (x[np.argmax(y)] - offset) / scale
        print(f"{name:>8} {mass:10.6f} {mode_ms:10.4f} {peak / 2**20:9.2f} {dt:8.1f}")
    except Exception as exc:
        if tracemalloc.is_tracing():
            tracemalloc.stop()
        print(f"{name:>8} failed: {type(exc).__name__}: {exc}")
