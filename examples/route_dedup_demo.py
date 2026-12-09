"""Route de-duplication service, offline replay.

The service receives GPS traces in small micro-batches and matches every
new trace against a set of known reference routes.  Coordinates come out
of the trace store as float32 (projected metres).  Once in a while two
long recorded routes are compared to decide whether they are the same
drive.

Run from the repository root after building the extensions:

    python examples/route_dedup_demo.py
"""
import os
import resource
import sys
import time

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import traj_dist.distance as tdist  # noqa: E402

METRICS = ["sspd", "hausdorff", "discret_frechet"]


def random_trace(rng, n, origin):
    steps = rng.normal(scale=12.0, size=(n, 2)) + rng.normal(scale=4.0, size=2)
    return (origin + np.cumsum(steps, axis=0)).astype(np.float32)


def build_store(rng, count, lo, hi):
    origins = rng.uniform(-2000.0, 2000.0, size=(count, 2))
    return [random_trace(rng, int(rng.integers(lo, hi)), origins[i]) for i in range(count)]


def maxrss_mib():
    r = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    return r / (1024.0 * 1024.0) if sys.platform == "darwin" else r / 1024.0


def main():
    rng = np.random.default_rng(20261209)
    refs = build_store(rng, 48, 6, 28)
    batches = [build_store(rng, int(rng.integers(3, 7)), 6, 28) for _ in range(120)]

    # Older callers converted every trace to float64 by hand before calling in.
    refs64 = [np.asarray(t, dtype=np.float64) for t in refs]
    batches64 = [[np.asarray(t, dtype=np.float64) for t in b] for b in batches]

    print("micro-batches: %d, references: %d" % (len(batches), len(refs)))
    for metric in METRICS:
        pairs = 0
        t0 = time.process_time()
        for b in batches64:
            m = tdist.cdist(b, refs64, metric=metric)
            pairs += m.size
        within = tdist.pdist(batches64[0] + batches64[1] + batches64[2], metric=metric)
        pairs += within.size
        dt = time.process_time() - t0
        print("%-16s %8d pairs  %7.3f s cpu  %10.0f pairs/s" % (metric, pairs, dt, pairs / dt))

    try:
        tdist.cdist(batches[0], refs, metric="sspd")
        print("float32 traces accepted directly")
    except Exception as exc:  # noqa: BLE001
        print("float32 traces rejected: %s: %s" % (type(exc).__name__, exc))

    long_a = random_trace(rng, 2600, np.zeros(2)).astype(np.float64)
    long_b = random_trace(rng, 2400, np.zeros(2)).astype(np.float64)
    before = maxrss_mib()
    t0 = time.process_time()
    for metric in METRICS:
        d = getattr(tdist, metric)(long_a, long_b)
        print("long routes %-16s %.6f" % (metric, d))
    print("long-route comparison: %.3f s cpu, peak RSS grew by %.1f MiB"
          % (time.process_time() - t0, maxrss_mib() - before))


if __name__ == "__main__":
    main()
