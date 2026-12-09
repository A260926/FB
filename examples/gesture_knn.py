"""k-nearest-neighbour lookup in a library of short gesture segments.

Builds a synthetic library of variable-length segments (single-channel and
3-axis accelerometer), then asks SubsequenceSearch for the k segments that are
closest to a query under windowed DTW, using the C implementation.

Run from the repository root after building the extensions in place:

    python setup.py build_ext --inplace
    python examples/gesture_knn.py
"""
import os
import sys
import time

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), os.pardir, "src"))
from dtaidistance.subsequence.subsequencesearch import subsequence_search  # noqa: E402


def make_library(rng, n, min_len, max_len, ndim):
    lib = []
    for _ in range(n):
        length = int(rng.integers(min_len, max_len + 1))
        shape = (length,) if ndim == 1 else (length, ndim)
        lib.append(rng.standard_normal(shape).cumsum(axis=0))
    return lib


def run(name, query, library, k, window, use_lb):
    t0 = time.perf_counter()
    search = subsequence_search(query, library, dists_options={"window": window},
                                use_lb=use_lb, use_c=True)
    best = search.kbest_matches_fast(k=k)
    elapsed = time.perf_counter() - t0
    top = ", ".join("#{}={:.4f}".format(m.idx, m.distance) for m in list(best)[:3])
    print("{:<8} segments={:<7d} k={:<3d} window={} time={:.3f}s  {:.0f} segments/s  top: {}".format(
        name, len(library), k, window, elapsed, len(library) / elapsed, top))


def main():
    rng = np.random.default_rng(20240607)
    lib_1d = make_library(rng, 200_000, 12, 50, 1)
    lib_3d = make_library(rng, 60_000, 12, 50, 3)
    q_1d = rng.standard_normal(32).cumsum()
    q_3d = rng.standard_normal((32, 3)).cumsum(axis=0)
    run("1-axis", q_1d, lib_1d, k=10, window=4, use_lb=True)
    run("3-axis", q_3d, lib_3d, k=10, window=4, use_lb=False)


if __name__ == "__main__":
    main()
