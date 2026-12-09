#!/usr/bin/env python
"""
Downsample one vehicle-day of telemetry the way the ingest job does before archiving:
each channel is treated as a polyline (sample index, value) -- or (lon, lat) for the
position track -- and simplified with RDP at the channel's tolerance.

Prints per-channel sample count, retained count and wall time.
"""

import time

import numpy as np

from simplification.cutil import simplify_coords, simplify_coords_idx


def gps_track(rng, n):
    heading = np.cumsum(rng.normal(0.0, 0.05, n))
    step = rng.uniform(0.5, 1.5, n)
    xy = np.c_[np.cumsum(step * np.cos(heading)), np.cumsum(step * np.sin(heading))]
    return xy * 1e-5 + [116.30, 39.90]


def analog(rng, n):
    t = np.arange(n, dtype=float)
    v = 85.0 + 6.0 * np.sin(t / 900.0) + np.cumsum(rng.normal(0.0, 0.01, n))
    return np.c_[t, v + rng.normal(0.0, 0.02, n)]


def state_channel(rng, n, levels, dwell=(5, 60)):
    out = np.empty(n)
    i, level = 0, 0
    while i < n:
        d = int(rng.integers(*dwell))
        out[i : i + d] = level
        i += d
        level = (level + int(rng.integers(1, levels))) % levels
    return np.c_[np.arange(n, dtype=float), out]


def main():
    rng = np.random.default_rng(2024)
    channels = [
        ("gps_track", gps_track(rng, 300_000), 2e-6),
        ("coolant_temp", analog(rng, 120_000), 0.05),
        ("battery_voltage", analog(rng, 120_000) / 7.0, 0.01),
        ("gear_selector", state_channel(rng, 100_000, 7), 0.5),
        ("door_relay", state_channel(rng, 100_000, 2), 0.5),
    ]
    total = 0.0
    for name, coords, eps in channels:
        coords = np.ascontiguousarray(coords)
        t0 = time.perf_counter()
        idx = simplify_coords_idx(coords, eps)
        pts = simplify_coords(coords, eps)
        dt = time.perf_counter() - t0
        total += dt
        assert len(idx) == len(pts)
        print(f"{name:16s} samples={len(coords):7d} kept={len(idx):6d} {dt * 1e3:9.1f} ms")
    print(f"{'total':16s} {total * 1e3:43.1f} ms")


if __name__ == "__main__":
    main()
