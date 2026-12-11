"""Run lladser_pe / lladser_ci on simulated sequencing runs.

Two quick looks:

* a deep run (about one million reads over ~5,000 taxa) -- how long one
  point estimate and one interval take;
* evenly mixed mock communities sequenced many times -- what the estimator
  reports on average.

Run from the repository root:  python3 examples/lladser_mock_community.py
"""

import os
import sys
import time

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

from skbio.diversity.alpha import lladser_pe, lladser_ci  # noqa: E402


def deep_run():
    rng = np.random.default_rng(7)
    p = rng.lognormal(0, 2.0, 5000)
    counts = rng.multinomial(1_000_000, p / p.sum())
    t0 = time.process_time()
    pe = lladser_pe(counts, r=10, seed=1)
    t1 = time.process_time()
    ci = lladser_ci(counts, r=10, seed=1)
    t2 = time.process_time()
    print(f"deep run: {counts.sum()} reads, {np.count_nonzero(counts)} taxa observed")
    print(f"  lladser_pe = {pe:.6g}   cpu {t1 - t0:.2f} s")
    print(f"  lladser_ci = ({ci[0]:.6g}, {ci[1]:.6g})   cpu {t2 - t1:.2f} s")
    again = lladser_pe(counts, r=10, seed=1)
    print(f"  lladser_pe again with seed=1 -> {again:.6g}")


def mock(n_strains, reads, reps=100, r=10):
    p = np.full(n_strains, 1.0 / n_strains)
    est = []
    for s in range(reps):
        counts = np.random.default_rng(500 + s).multinomial(reads, p)
        est.append(lladser_pe(counts, r=r, seed=s))
    est = np.array(est)
    ok = ~np.isnan(est)
    mean = est[ok].mean() if ok.any() else float("nan")
    print(f"even mock, {n_strains} strains (each {1.0 / n_strains:.4g} of the "
          f"community), {reads} reads x {reps} runs: mean lladser_pe = {mean:.4g}, "
          f"nan in {np.count_nonzero(~ok)} runs")


if __name__ == "__main__":
    deep_run()
    mock(8, 4000)
    mock(25, 20000)
