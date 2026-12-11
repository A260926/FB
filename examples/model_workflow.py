"""Population-model and fit post-processing workflow used by the lab.

Run from the repository root:

    python3 examples/model_workflow.py
"""

import copy
import os
import pickle
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from uncertainties import correlated_values, covariance_matrix, ufloat  # noqa: E402


def population(generations):
    growth = ufloat(3.7, 0.01, "growth")
    x = ufloat(0.3, 0.001, "x0")
    for _ in range(generations):
        x = growth * x * (1 - x)
    return x


def part_model():
    print("== population model ==")
    for gens in (8, 12, 16, 18, 20):
        x = population(gens)
        t0 = time.process_time()
        sd = x.std_dev
        dt = time.process_time() - t0
        print(f"generations={gens:2d}  value={x.nominal_value:.6f}  std={sd:.6g}  cpu={dt:.3f}s")


def part_fit_copy():
    print("== fitted parameters ==")
    amp, rate = correlated_values([2.0, 0.5], [[0.04, 0.018], [0.018, 0.01]], tags=["amp", "rate"])
    result = {"amp": amp, "rate": rate}
    for label, res in (
        ("original", result),
        ("pickle", pickle.loads(pickle.dumps(result))),
        ("deepcopy", copy.deepcopy(result)),
    ):
        cov = covariance_matrix([res["amp"], res["rate"]])
        diff = res["amp"] - 4 * res["rate"]
        print(f"{label:9s} cov(amp,rate)={cov[0][1]:+.6f}  std(amp-4*rate)={diff.std_dev:.6f}")


def part_accumulation():
    print("== long accumulation ==")
    for n in (300, 3000, 30000):
        total = sum(ufloat(1.0, 0.1) for _ in range(n))
        for label, fn in (("deepcopy", copy.deepcopy), ("pickle", lambda v: pickle.loads(pickle.dumps(v)))):
            try:
                print(f"n={n:5d} {label:8s} std={fn(total).std_dev:.6f}")
            except Exception as exc:  # report and continue
                print(f"n={n:5d} {label:8s} {type(exc).__name__}: {exc}")


if __name__ == "__main__":
    part_model()
    part_fit_copy()
    part_accumulation()
