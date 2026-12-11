"""Sobol' analysis on test functions with known indices.

Run from the repository root:

    PYTHONPATH=src python examples/sobol/sobol_check.py
"""

import time
import tracemalloc

import numpy as np

from SALib.analyze import sobol
from SALib.sample import sobol as sobol_sample
from SALib.test_functions import Ishigami, Sobol_G


def show(title, names, S, s1_true, st_true):
    print(f"\n== {title}")
    print(f"{'name':>6} {'S1':>8} {'+/-':>7} {'S1 ref':>8} {'ST':>8} {'+/-':>7} {'ST ref':>8}")
    for j, n in enumerate(names):
        print(
            f"{n:>6} {S['S1'][j]:8.4f} {S['S1_conf'][j]:7.4f} {s1_true[j]:8.4f}"
            f" {S['ST'][j]:8.4f} {S['ST_conf'][j]:7.4f} {st_true[j]:8.4f}"
        )


# Ishigami, a = 7, b = 0.1
ishigami = {
    "num_vars": 3,
    "names": ["x1", "x2", "x3"],
    "bounds": [[-np.pi, np.pi]] * 3,
}
for N in (1000, 2048):
    X = sobol_sample.sample(ishigami, N, calc_second_order=True, seed=11)
    Y = Ishigami.evaluate(X)
    S = sobol.analyze(ishigami, Y, calc_second_order=True, seed=12)
    show(
        f"Ishigami N={N}",
        ishigami["names"],
        S,
        [0.3139, 0.4424, 0.0],
        [0.5576, 0.4424, 0.2437],
    )
    print(f"   S2(x1,x3) = {S['S2'][0, 2]:.4f} +/- {S['S2_conf'][0, 2]:.4f}  ref 0.2437")

# Sobol' G function
a = np.array([0, 0.5, 3, 9, 99, 99])
g_problem = {
    "num_vars": len(a),
    "names": [f"g{i}" for i in range(len(a))],
    "bounds": [[0, 1]] * len(a),
}
X = sobol_sample.sample(g_problem, 4096, calc_second_order=False, seed=21)
Y = Sobol_G.evaluate(X, a)
S = sobol.analyze(g_problem, Y, calc_second_order=False, seed=22)
show(
    "Sobol' G N=4096",
    g_problem["names"],
    S,
    Sobol_G.sensitivity_index(a),
    Sobol_G.total_sensitivity_index(a),
)

# A larger run: wall time and traced peak memory of analyze()
D = 8
big = {"num_vars": D, "names": [f"p{i}" for i in range(D)], "bounds": [[0, 1]] * D}
X = sobol_sample.sample(big, 2**13, calc_second_order=True, seed=31)
Y = Sobol_G.evaluate(X, np.array([0, 1, 2, 4.5, 9, 30, 99, 99]))
tracemalloc.start()
t0 = time.perf_counter()
sobol.analyze(big, Y, calc_second_order=True, num_resamples=1000, seed=32)
dt = time.perf_counter() - t0
peak = tracemalloc.get_traced_memory()[1]
tracemalloc.stop()
print(f"\nanalyze D={D} N=8192 R=1000: {dt:.2f} s, peak {peak / 2**20:.1f} MiB")
