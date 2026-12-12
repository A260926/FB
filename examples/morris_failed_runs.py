"""Inspect a small design with one unavailable run."""
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))
from SALib.analyze import morris

steps = np.vstack([np.zeros(4), np.tri(4)]) * (2 / 3)
data = np.tile(steps, (5, 1))
outputs = data @ np.asarray([1.0, 2.0, -4.0, 3.0])
outputs[2] = np.nan
problem = {"num_vars": 4, "names": list("abcd"), "bounds": [[0, 1]] * 4}
report = morris.analyze(problem, data, outputs, num_resamples=8, seed=12)
print("finite factor effects", int(np.sum(np.isfinite(np.ma.asarray(report["mu"]).filled(np.nan)))), "/ 4")
print("effects", np.ma.asarray(report["mu"]).filled(np.nan))
