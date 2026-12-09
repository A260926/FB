"""Swath -> regular grid nearest-neighbour lookup, the way the resampling
pipeline calls pykdtree.  Run from the repository root after building
in place (python setup.py build_ext --inplace)."""
import os
import sys
import time
import tracemalloc

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from pykdtree.kdtree import KDTree  # noqa: E402


def lonlat2xyz(lon, lat, dtype):
    lon, lat = np.radians(lon), np.radians(lat)
    # stacked per coordinate, then transposed to (n, 3) like the pipeline does
    return np.array([np.cos(lat) * np.cos(lon),
                     np.cos(lat) * np.sin(lon),
                     np.sin(lat)], dtype=dtype).T


def main():
    rng = np.random.default_rng(2024)
    n = 600_000
    swath_lon = rng.uniform(-10, 10, n)
    swath_lat = rng.uniform(30, 60, n)
    invalid = rng.random(n) < 0.05
    roi = 0.002  # radius of influence on the unit sphere

    for dtype in (np.float64, np.float32):
        tree = KDTree(np.ascontiguousarray(lonlat2xyz(swath_lon, swath_lat, dtype)))
        glon, glat = np.meshgrid(np.linspace(-20, 20, 1000), np.linspace(20, 70, 800))
        grid = lonlat2xyz(glon.ravel(), glat.ravel(), dtype)
        name = np.dtype(dtype).name

        tile = lonlat2xyz(glon.ravel()[:4000], glat.ravel()[:4000] + 25, dtype)
        _, i_a = tree.query(tile, k=1, distance_upper_bound=roi, mask=invalid)
        _, i_b = tree.query(np.ascontiguousarray(tile), k=1, distance_upper_bound=roi, mask=invalid)
        print(f"{name}: tile of {len(tile)} points, {np.count_nonzero(i_a != i_b)} neighbour indices "
              f"differ between the transposed stack and a contiguous copy of the same points")

        tree.query(grid[:10000], k=1, distance_upper_bound=roi, mask=invalid)
        tracemalloc.start()
        t0 = time.perf_counter()
        d, i = tree.query(grid, k=1, distance_upper_bound=roi, mask=invalid)
        elapsed = time.perf_counter() - t0
        _, peak = tracemalloc.get_traced_memory()
        tracemalloc.stop()
        res = d.nbytes + i.nbytes
        print(f"{name}: grid of {len(grid)} points in {elapsed:.3f}s, traced peak {peak / 2**20:.1f} MiB "
              f"for {res / 2**20:.1f} MiB of results (x{peak / res:.2f}), "
              f"{np.count_nonzero(np.isfinite(d))} grid points matched")


if __name__ == "__main__":
    main()
