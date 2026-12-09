#!/usr/bin/env python3
"""Audit regular-axis bin assignment against the axis' own edges.

Fills quantised readings into a few regular axes and compares the histogram
with a count made directly from ``axis.edges`` (bin i holds e[i] <= x < e[i+1]).
Also compares a fine histogram merged with ``bh.rebin`` against a coarse
histogram filled directly, and reports fill CPU time on transformed axes.
"""

from __future__ import annotations

import time

import numpy as np

import boost_histogram as bh


def edge_count(ax: bh.axis.Regular, values: np.ndarray) -> np.ndarray:
    e = np.asarray(ax.edges)
    idx = np.searchsorted(e, values, side="right") - 1
    idx = np.where(np.isnan(values), ax.size, np.minimum(idx, ax.size))
    out = np.zeros(ax.size + 2)
    np.add.at(out, idx + 1, 1)
    return out


def audit(name: str, ax: bh.axis.Regular, values: np.ndarray) -> None:
    h = bh.Histogram(ax)
    h.fill(values)
    got = np.asarray(h.view(flow=True))
    ref = edge_count(ax, values)
    diff = np.flatnonzero(got != ref)
    print(f"{name:28s} values={len(values):8d}  bins disagreeing with edges: {len(diff)}")
    for i in diff[:3]:
        print(f"    flow-index {i}: histogram={got[i]:.0f} edges-count={ref[i]:.0f}")


def main() -> None:
    rng = np.random.default_rng(1)
    # ADC readings quantised to 1e-3 V, plus a few saturated / invalid samples
    volts = np.round(rng.uniform(0.0, 5.0, 200_000), 3)
    volts = np.concatenate([volts, [np.nan, np.inf, -np.inf]])
    audit("Regular(500, 0, 5)", bh.axis.Regular(500, 0.0, 5.0), volts)
    audit("Regular(5000, 0.1, 5.1)", bh.axis.Regular(5000, 0.1, 5.1), volts)

    # energies in keV, quantised to 0.5 keV
    kev = np.round(10 ** rng.uniform(0, 4, 200_000) * 2) / 2
    audit(
        "Regular(400, 1, 1e4, log)",
        bh.axis.Regular(400, 1.0, 1e4, transform=bh.axis.transform.log),
        kev,
    )
    audit(
        "Regular(400, 1, 1e4, pow 2)",
        bh.axis.Regular(400, 1.0, 1e4, transform=bh.axis.transform.Pow(2)),
        kev,
    )

    fine_ax = bh.axis.Regular(600, 0.5, 1e4, transform=bh.axis.transform.Pow(2.5))
    fine = bh.Histogram(fine_ax)
    fine.fill(kev)
    coarse = bh.Histogram(bh.axis.Regular(200, 0.5, 1e4, transform=bh.axis.transform.Pow(2.5)))
    coarse.fill(kev)
    merged = fine[:: bh.rebin(3)]
    print("rebin(3) of fine == coarse filled directly:", merged == coarse)
    try:
        merged + coarse
        print("merged + coarse: ok")
    except ValueError as err:
        print("merged + coarse failed:", err)

    big = 10 ** rng.uniform(-1, 5, 2_000_000)
    for name, tr in (("log", bh.axis.transform.log), ("pow 2.5", bh.axis.transform.Pow(2.5))):
        h = bh.Histogram(bh.axis.Regular(2000, 0.1, 1e5, transform=tr))
        t0 = time.process_time()
        for _ in range(5):
            h.fill(big)
        dt = time.process_time() - t0
        print(f"fill 5 x 2M on {name:8s} axis: {dt:.3f} s CPU")


if __name__ == "__main__":
    main()
