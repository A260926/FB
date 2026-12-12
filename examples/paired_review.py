"""Inspect paired leave-one-out estimates and their workspace on a small sample."""
from pathlib import Path
import sys
import tempfile
import tracemalloc

import numpy as np


def run():
    from resample.jackknife import bias, resample, variance

    sample = np.array([4., 15., 8., 23.])
    weights = np.array([1., 1.5, 2., 3.])
    stored = list(resample(sample, weights))
    first_x, first_w = stored[0]
    print("first retained pair", first_x.tolist(), first_w.tolist())
    try:
        print("paired bias", bias(lambda x, w: np.average(x, weights=w), sample, weights))
    except TypeError as error:
        print("paired bias error", type(error).__name__)

    grid = np.arange(1024, dtype=float)
    tracemalloc.start()
    spread = variance(lambda x: x[0] + grid, np.linspace(0.5, 2.0, 64))
    print("summary width", len(spread), "peak bytes", tracemalloc.get_traced_memory()[1])
    tracemalloc.stop()


if __name__ == "__main__":
    source = Path(__file__).resolve().parents[1] / "src"
    with tempfile.TemporaryDirectory() as work:
        # The source tree is checked out without its dynamic build metadata.
        info = Path(work) / "resample-0.dist-info"
        info.mkdir()
        (info / "METADATA").write_text("Name: resample\nVersion: 0\n", encoding="utf-8")
        sys.path[:0] = [str(source), work]
        run()
