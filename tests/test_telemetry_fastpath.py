# -*- coding: utf-8 -*-
"""
Regression tests for the telemetry-ingest performance work.

The RDP entry points must keep the exact historical result for continuous
tracks and all supported input layouts, while the state-channel fast path
may choose different points as long as the result is a legal RDP-style
simplification and retains no more than ~1% (plus two) points compared with
a reference RDP run.
"""

import math
import sys

import numpy as np
import pytest

from simplification.cutil import simplify_coords, simplify_coords_idx

sys.setrecursionlimit(100_000)


# ---------------------------------------------------------------------------
# Workload generators (same shapes/distributions as examples/telemetry_downsample.py)
# ---------------------------------------------------------------------------

def gps_track(rng, n):
    heading = np.cumsum(rng.normal(0.0, 0.05, n))
    step = rng.uniform(0.5, 1.5, n)
    xy = np.c_[np.cumsum(step * np.cos(heading)), np.cumsum(step * np.sin(heading))]
    return np.ascontiguousarray(xy * 1e-5 + [116.30, 39.90])


def analog(rng, n):
    t = np.arange(n, dtype=float)
    v = 85.0 + 6.0 * np.sin(t / 900.0) + np.cumsum(rng.normal(0.0, 0.01, n))
    return np.ascontiguousarray(np.c_[t, v + rng.normal(0.0, 0.02, n)])


def state_channel(rng, n, levels, dwell=(5, 60)):
    out = np.empty(n)
    i, level = 0, 0
    while i < n:
        d = int(rng.integers(*dwell))
        out[i : i + d] = level
        i += d
        level = (level + int(rng.integers(1, levels))) % levels
    return np.ascontiguousarray(np.c_[np.arange(n, dtype=float), out])


def counter_channel(rng, n, pulse_p=0.02):
    pulses = rng.random(n) < pulse_p
    increments = pulses.astype(np.float64) * rng.integers(1, 3, n).astype(np.float64)
    count = np.cumsum(increments)
    return np.ascontiguousarray(np.c_[np.arange(n, dtype=float), count])


# ---------------------------------------------------------------------------
# Validators / reference
# ---------------------------------------------------------------------------

def assert_legal_polyline(coords, indices, epsilon):
    """Check every contract clause of a simplified result."""
    coords = np.asarray(coords, dtype=np.float64)
    indices = np.asarray(indices)
    n = coords.shape[0]

    assert indices.ndim == 1 and indices.size >= 2
    assert int(indices[0]) == 0
    assert int(indices[-1]) == n - 1
    assert np.all(np.diff(indices) > 0), "indices must be strictly increasing"
    assert int(indices.max()) < n

    slack = 1e-9 * max(1.0, abs(float(epsilon))) + 1e-12
    worst = 0.0
    for left, right in zip(indices[:-1], indices[1:]):
        l, r = int(left), int(right)
        if r - l <= 1:
            continue
        interior = coords[l + 1 : r]
        a = coords[l]
        b = coords[r]
        chord = b - a
        length_sq = float(chord @ chord)
        if length_sq == 0.0:
            dist = np.hypot(interior[:, 0] - a[0], interior[:, 1] - a[1])
        else:
            t = ((interior - a) @ chord) / length_sq
            t = np.clip(t, 0.0, 1.0)
            projection = a + t[:, None] * chord
            dist = np.hypot(
                interior[:, 0] - projection[:, 0],
                interior[:, 1] - projection[:, 1],
            )
        worst = max(worst, float(dist.max()))
        assert dist.max() <= epsilon + slack, (
            f"deleted point too far from segment {l}-{r}: "
            f"max={dist.max()!r} eps={epsilon!r}"
        )
    return worst


def reference_rdp_indices(coords, epsilon):
    """Marker-iterative RDP with point-to-segment distance and right-most ties."""
    coords = np.asarray(coords, dtype=np.float64)
    n = len(coords)
    if epsilon <= 0.0 or n <= 2:
        return list(range(n))

    keep = bytearray(n)
    keep[0] = 1
    keep[n - 1] = 1
    stack = [(0, n - 1)]
    while stack:
        l, r = stack.pop()
        if r - l <= 1:
            continue
        ax, ay = coords[l]
        bx, by = coords[r]
        dx, dy = bx - ax, by - ay
        length_sq = dx * dx + dy * dy
        best_i, best_d = l, 0.0
        for i in range(l + 1, r):
            px, py = coords[i]
            if length_sq == 0.0:
                distance = math.hypot(px - ax, py - ay)
            else:
                t = ((px - ax) * dx + (py - ay) * dy) / length_sq
                t = min(1.0, max(0.0, t))
                qx = ax + t * dx
                qy = ay + t * dy
                distance = math.hypot(px - qx, py - qy)
            if distance >= best_d:
                best_d = distance
                best_i = i
        if best_d > epsilon:
            keep[best_i] = 1
            stack.append((best_i, r))
            stack.append((l, best_i))
    return [i for i in range(n) if keep[i]]


# ---------------------------------------------------------------------------
# Contract tests on the example-scale workloads (the production pain points)
# ---------------------------------------------------------------------------

@pytest.mark.parametrize(
    "factory,epsilon",
    [
        (lambda rng: state_channel(rng, 100_000, 2), 0.5),   # door relay
        (lambda rng: state_channel(rng, 100_000, 7), 0.5),   # gear selector
        (lambda rng: counter_channel(rng, 100_000, 0.02), 1.0),
        (lambda rng: counter_channel(rng, 100_000, 0.15), 1.0),
    ],
)
def test_example_scale_state_channels_are_legal(factory, epsilon):
    rng = np.random.default_rng(2024)
    coords = factory(rng)

    idx = simplify_coords_idx(coords, epsilon)
    idx = np.asarray(idx)
    assert idx.dtype == np.uintp
    assert_legal_polyline(coords, idx, epsilon)

    result = simplify_coords(coords, epsilon)
    assert isinstance(result, np.ndarray)
    assert result.dtype == np.float64
    assert result.shape == (len(idx), 2)
    # Coordinate output and index output must correspond one-to-one.
    np.testing.assert_array_equal(result, coords[idx])


def test_example_scale_continuous_channels_keep_contract():
    rng = np.random.default_rng(2024)
    gps = gps_track(rng, 300_000)
    coolant = analog(rng, 120_000)
    battery = analog(rng, 120_000) / 7.0

    for coords, epsilon in [(gps, 2e-6), (coolant, 0.05), (battery, 0.01)]:
        idx = np.asarray(simplify_coords_idx(coords, epsilon))
        assert_legal_polyline(coords, idx, epsilon)
        result = simplify_coords(coords, epsilon)
        np.testing.assert_array_equal(result, coords[idx])


# ---------------------------------------------------------------------------
# Count fidelity for the relaxed state/outline category, at small scale so a
# Python reference RDP is cheap.
# ---------------------------------------------------------------------------

@pytest.mark.parametrize("seed", range(8))
@pytest.mark.parametrize(
    "kind", ["relay", "gear", "counter", "staircase"]
)
def test_state_fast_path_count_within_bound(seed, kind):
    rng = np.random.default_rng(10_000 + seed)
    n = 1_200 + int(rng.integers(0, 1_500))
    if kind == "relay":
        coords = state_channel(rng, n, 2, dwell=(3, 40))
        epsilon = float(rng.choice([0.1, 0.25, 0.5]))
    elif kind == "gear":
        coords = state_channel(rng, n, 7, dwell=(3, 40))
        epsilon = float(rng.choice([0.1, 0.25, 0.5]))
    elif kind == "counter":
        coords = counter_channel(rng, n, float(rng.uniform(0.01, 0.1)))
        epsilon = 1.0
    else:
        # Axis-aligned raster-mask contour-like staircase.
        w, h = 40.0 + rng.random() * 30, 30.0 + rng.random() * 20
        raw = []
        x = 0.0
        while x < w:
            raw.append((x, float(rng.integers(-1, 2))))
            x += 1.0
        y = 0.0
        while y < h:
            raw.append((w + float(rng.integers(-1, 2)), y))
            y += 1.0
        x = w
        while x > 0:
            raw.append((x, h + float(rng.integers(-1, 2))))
            x -= 1.0
        y = h
        while y > 0:
            raw.append((float(rng.integers(-1, 2)), y))
            y -= 1.0
        coords = np.asarray(raw[:n] if len(raw) >= n else raw, dtype=np.float64)
        if len(coords) < 3:
            pytest.skip("degenerate contour")
        epsilon = 1.5

    reference = reference_rdp_indices(coords, epsilon)
    actual = np.asarray(simplify_coords_idx(coords, epsilon))
    assert_legal_polyline(coords, actual, epsilon)
    bound = math.ceil(1.01 * len(reference)) + 2
    assert len(actual) <= bound, (
        f"{kind} seed={seed}: retained {len(actual)} vs reference {len(reference)} "
        f"(bound {bound})"
    )


def test_rotated_outline_is_legal_and_bounded():
    rng = np.random.default_rng(4242)
    n = 4_000
    base = state_channel(rng, n, 4, dwell=(2, 12))
    angle = np.pi / 7.0
    c, s = np.cos(angle), np.sin(angle)
    x, y = base[:, 0], base[:, 1]
    rotated = np.ascontiguousarray(np.c_[x * c - y * s, x * s + y * c])
    idx = np.asarray(simplify_coords_idx(rotated, 0.5))
    assert_legal_polyline(rotated, idx, 0.5)
    reference = reference_rdp_indices(rotated, 0.5)
    assert len(idx) <= math.ceil(1.01 * len(reference)) + 2


# ---------------------------------------------------------------------------
# Input forms and tolerance edge cases required by the compatibility contract
# ---------------------------------------------------------------------------

COORDS = [[0.0, 0.0], [5.0, 4.0], [11.0, 5.5], [17.3, 3.2], [27.8, 0.1]]
EXPECTED_IDX = [0, 1, 2, 4]


@pytest.mark.parametrize(
    "coords",
    [
        np.array(COORDS),
        np.asfortranarray(COORDS),
        np.array(COORDS, dtype=np.float32),
        np.repeat(np.array(COORDS), 2, axis=0)[::2],
        COORDS,
        tuple(map(tuple, COORDS)),
    ],
)
def test_supported_input_forms(coords):
    idx = simplify_coords_idx(coords, 1.0)
    assert list(np.asarray(idx).tolist()) == EXPECTED_IDX
    result = simplify_coords(coords, 1.0)
    np.testing.assert_allclose(np.asarray(result), np.array(COORDS)[EXPECTED_IDX], rtol=1e-6)


@pytest.mark.parametrize("epsilon", [0.0, -1.0, -0.5])
def test_non_positive_epsilon_returns_every_point(epsilon):
    coords = np.array(COORDS)
    idx = np.asarray(simplify_coords_idx(coords, epsilon))
    assert idx.tolist() == [0, 1, 2, 3, 4]
    result = np.asarray(simplify_coords(coords, epsilon))
    np.testing.assert_array_equal(result, coords)


def test_one_and_two_point_inputs():
    one = np.array([[5.0, 4.0]])
    assert np.asarray(simplify_coords_idx(one, 1.0)).tolist() == [0]
    np.testing.assert_array_equal(np.asarray(simplify_coords(one, 1.0)), one)

    two = [[0.0, 0.0], [3.0, 4.0]]
    assert simplify_coords_idx(two, 1.0) == [0, 1]
    assert simplify_coords(two, 1.0) == two


def test_empty_input_returned_unchanged():
    assert simplify_coords([], 1.0) == []
    assert simplify_coords_idx([], 1.0) == []
    empty = np.zeros((0, 2), dtype=np.float64)
    out = simplify_coords(empty, 1.0)
    assert isinstance(out, np.ndarray) and out.shape == (0, 2)
