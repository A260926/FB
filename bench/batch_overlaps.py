"""Batch overlap join benchmark: a genome-scale interval index queried with
large numpy batches, the way pyranges' join/overlap drives ncls.

Run from the repository root after building the extensions in place.
"""
import os
import resource
import subprocess
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from ncls import NCLS  # noqa: E402

GENOME = 50_000_000


def current_rss():
    if sys.platform.startswith("linux"):
        with open("/proc/self/statm") as fh:
            return int(fh.read().split()[1]) * os.sysconf("SC_PAGE_SIZE")
    out = subprocess.run(["ps", "-o", "rss=", "-p", str(os.getpid())],
                         capture_output=True, text=True).stdout
    return int(out.strip()) * 1024


def peak_rss():
    peak = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    return peak if sys.platform == "darwin" else peak * 1024


def make_index(rng, n, max_len):
    starts = np.sort(rng.integers(0, GENOME, n)).astype(np.int64)
    ends = starts + rng.integers(1, max_len, n)
    return NCLS(starts, ends, np.arange(n, dtype=np.int64))


def main():
    rng = np.random.default_rng(2024)
    index = make_index(rng, 1_000_000, 1_000)

    n_queries = 200_000
    q_starts = rng.integers(0, GENOME, n_queries).astype(np.int64)
    q_ends = q_starts + rng.integers(0, 3_000, n_queries)
    q_ids = np.arange(n_queries, dtype=np.int64)

    before = current_rss()
    t0 = time.perf_counter()
    left, right = index.all_overlaps_both(q_starts, q_ends, q_ids)
    elapsed = time.perf_counter() - t0
    grown = max(0, peak_rss() - before)

    result_bytes = left.nbytes + right.nbytes
    print("queries        %d" % n_queries)
    print("overlap pairs  %d" % len(left))
    print("batch time     %.3f s" % elapsed)
    print("result arrays  %.1f MiB" % (result_bytes / 2**20))
    print("peak RSS grew  %.1f MiB (%.2fx result)" % (grown / 2**20, grown / max(result_bytes, 1)))


if __name__ == "__main__":
    main()
