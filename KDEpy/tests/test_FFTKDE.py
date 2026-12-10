#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Tests for the FFTKDE.
"""

import itertools

import numpy as np
import pytest

from KDEpy.FFTKDE import FFTKDE
from KDEpy.NaiveKDE import NaiveKDE

args = list(itertools.product([[-1, 0, 1, 10], [1, 2, 3, 4], [1, 1, 1, 2]], [1, 2, 3]))


@pytest.mark.parametrize("data, split_index", args)
def test_additivity(data, split_index):
    """
    Test the additive propery of the KDE.

    TODO: Parameterize this test w.r.t implementation.
    """
    x = np.linspace(-10, 12)

    # Fit to add data
    y = FFTKDE("epa").fit(data).evaluate(x)

    # Fit to splits, and compensate for smaller data using weights
    weight_1 = split_index / len(data)
    y_1 = FFTKDE("epa").fit(data[:split_index]).evaluate(x) * weight_1

    weight_2 = (len(data) - split_index) / len(data)
    y_2 = FFTKDE("epa").fit(data[split_index:]).evaluate(x) * weight_2

    # Additive property of the functions
    assert np.allclose(y, y_1 + y_2)


@pytest.mark.parametrize("data, split_index", args)
def test_additivity_with_weights(data, split_index):
    """
    Test the additive propery of the KDE.

    TODO: Parameterize this test w.r.t implementation.
    """

    x = np.linspace(-10, 15)
    weights = np.arange(len(data)) + 1
    weights = weights / np.sum(weights)

    # Fit to add data
    y = FFTKDE("epa").fit(data, weights).evaluate(x)

    # Split up the data and the weights
    data = list(data)
    weights = list(weights)
    data_first_split = data[:split_index]
    data_second_split = data[split_index:]
    weights_first_split = weights[:split_index]
    weights_second_split = weights[split_index:]

    # Fit to splits, and compensate for smaller data using weights
    y_1 = FFTKDE("epa").fit(data_first_split, weights_first_split).evaluate(x) * sum(weights_first_split)

    y_2 = FFTKDE("epa").fit(data_second_split, weights_second_split).evaluate(x) * sum(weights_second_split)

    # Additive property of the functions
    assert np.allclose(y, y_1 + y_2)


args = itertools.product([[-1, 0, 1, 10], [1, 2, 3, 4], [1, 1, 1, 2], [0.1]], [1, 2, 3])


@pytest.mark.parametrize("data, bw", args)
def test_against_naive_KDE(data, bw):
    """
    The the FFTKDE against a naive KDE without weights.
    """

    # Higher accuracy when num gets larger
    x = np.linspace(min(data) - bw, max(data) + bw, num=2**10)

    y1 = NaiveKDE("epa", bw=bw).fit(data, weights=None).evaluate(x)
    y2 = FFTKDE("epa", bw=bw).fit(data, weights=None).evaluate(x)

    assert np.allclose(y1, y2, atol=10e-5)


args = itertools.product([[-1, 0, 1, 10], [1, 2, 3, 4], [1, 1, 1, 2], [0.1]], [1, 2, 3])


@pytest.mark.parametrize("data, bw", args)
def test_against_naive_KDE_w_weights(data, bw):
    """
    The the FFTKDE against a naive KDE with weights.
    """

    # Higher accuracy when num gets larger
    x = np.linspace(min(data) - bw, max(data) + bw, num=2**10)
    weights = np.arange(len(data)) + 1

    y1 = NaiveKDE("epa", bw=bw).fit(data, weights=weights).evaluate(x)
    y2 = FFTKDE("epa", bw=bw).fit(data, weights=weights).evaluate(x)

    assert np.allclose(y1, y2, atol=10e-4)


def FFTKDE_test_grid_inside_data_1D():
    """
    When using a custom grid, an error should be raised if the data is not
    contained in the grid. The linear binning routine will crash if this
    is not the case. See Issue:
    https://github.com/tommyod/KDEpy/issues/7
    """
    data = np.array([0, 1, 2, 3, 4, 5])
    grid = np.linspace(-1, 6, num=2**6)
    FFTKDE().fit(data).evaluate(grid)  # This should cause no problem

    with pytest.raises(ValueError):
        bad_grid = np.linspace(2, 6, num=2**6)
        FFTKDE().fit(data).evaluate(bad_grid)

    with pytest.raises(ValueError):
        bad_grid = np.linspace(-2, 4, num=2**6)
        FFTKDE().fit(data).evaluate(bad_grid)

    with pytest.raises(ValueError):
        bad_grid = np.linspace(0, 5, num=2**6)
        FFTKDE().fit(data).evaluate(bad_grid)


def FFTKDE_test_grid_inside_data_2D():
    """
    When using a custom grid, an error should be raised if the data is not
    contained in the grid. The linear binning routine will crash if this
    is not the case. See Issue:
    https://github.com/tommyod/KDEpy/issues/7
    """
    data = np.array([[0, 0], [0, 1], [1, 0], [1, 1]])
    grid, y = FFTKDE().fit(data).evaluate()  # To get a grid

    with pytest.raises(ValueError):
        data = np.array([[0, 0], [0, 1], [1, 0], [1, 1], [0, 6]])
        FFTKDE().fit(data).evaluate(grid)

    with pytest.raises(ValueError):
        data = np.array([[0, 0], [0, 1], [1, 0], [1, 1], [0, -4]])
        FFTKDE().fit(data).evaluate(grid)

    with pytest.raises(ValueError):
        data = np.array([[0, 0], [0, 1], [1, 0], [1, 1], [0, 100]])
        FFTKDE().fit(data).evaluate(grid)


def _latency_data(n=5000, seed=7):
    """A bimodal positive data set resembling request latencies (in ms)."""
    rng = np.random.default_rng(seed)
    n_hit = int(n * 0.75)
    return np.abs(np.concatenate([rng.gamma(2.0, 4.0, n_hit), rng.normal(150.0, 18.0, n - n_hit)]))


@pytest.mark.parametrize("bw", [0.5, 5.0, 60.0, 400.0])
def test_density_integrates_to_one_on_auto_grid(bw):
    """
    The density on the automatic grid must integrate to one. Truncating the
    kernel at the grid (or neglecting the discretization of the kernel) used to
    lose a growing fraction of the mass for wide bandwidths.
    """
    data = _latency_data()
    x, y = FFTKDE(kernel="gaussian", bw=bw).fit(data).evaluate(4096)
    mass = np.sum(y) * (x[1] - x[0])
    assert abs(mass - 1.0) < 1e-4


@pytest.mark.parametrize("scale", [1e-6, 1e-3, 1e3, 1e6])
def test_density_is_invariant_under_scaling(scale):
    """
    Rescaling the unit of the data (and the bandwidth) must not change the
    density once converted back to the original units.
    """
    data = _latency_data()
    x_ref, y_ref = FFTKDE(kernel="gaussian", bw=60.0).fit(data).evaluate(4096)

    x, y = FFTKDE(kernel="gaussian", bw=60.0 * scale).fit(data * scale).evaluate(4096)
    y_back = np.interp(x_ref, x / scale, y * scale)
    assert np.abs(y_back - y_ref).sum() / np.abs(y_ref).sum() < 2e-4


@pytest.mark.parametrize("offset", [1e9, 1e10, 1.7e12])
def test_density_is_invariant_under_epoch_offset(offset):
    """
    Adding a large epoch offset to the data must not change the density.
    Evaluating such a batch used to raise an AssertionError because the grid
    was no longer numerically equidistant.
    """
    data = _latency_data()
    x_ref, y_ref = FFTKDE(kernel="gaussian", bw=60.0).fit(data).evaluate(4096)

    x, y = FFTKDE(kernel="gaussian", bw=60.0).fit(data + offset).evaluate(4096)
    y_back = np.interp(x_ref, x - offset, y)
    assert np.abs(y_back - y_ref).sum() / np.abs(y_ref).sum() < 2e-4


def test_integer_weights_match_repetition():
    """Integer weights must give the same result as repeating the samples."""
    data = np.array([0.0, 0.2, 1.0, 2.0, 2.5])
    weights = np.array([1.0, 2.0, 3.0, 4.0, 5.0])
    grid = np.linspace(-2, 4, 2**10)
    y_w = FFTKDE(kernel="epa", bw=0.5).fit(data, weights).evaluate(grid)
    y_r = FFTKDE(kernel="epa", bw=0.5).fit(np.repeat(data, weights.astype(int))).evaluate(grid)
    assert np.allclose(y_w, y_r, atol=1e-9)


def test_constant_weights_match_unweighted():
    """A constant weight vector must give the same result as no weights."""
    data = np.array([0.0, 0.2, 1.0, 2.0, 2.5])
    grid = np.linspace(-2, 4, 2**10)
    y_c = FFTKDE(kernel="epa", bw=0.5).fit(data, np.ones_like(data)).evaluate(grid)
    y_u = FFTKDE(kernel="epa", bw=0.5).fit(data).evaluate(grid)
    assert np.allclose(y_c, y_u, atol=1e-9)


@pytest.mark.parametrize("bw", [0.5, 2.0, 10.0])
def test_against_exact_gaussian_on_tight_grid(bw):
    """
    Compare against the exact Gaussian KDE on a grid that only just encloses
    the data. The maximum error, relative to the peak, must be small.
    """
    data = np.array([0.0, 0.1, 0.3, 0.7, 1.0])
    lo, hi = data.min(), data.max()
    pad = 1e-3 * (hi - lo)
    grid = np.linspace(lo - pad, hi + pad, 2**12)
    y = FFTKDE(kernel="gaussian", bw=bw).fit(data).evaluate(grid)

    z = (grid[:, None] - data[None, :]) / bw
    ref = np.exp(-0.5 * z * z).sum(axis=1) / (len(data) * bw * np.sqrt(2 * np.pi))
    assert np.max(np.abs(y - ref)) / ref.max() < 2e-3


def test_tree_kde_default_precision():
    """TreeKDE at the default precision must be accurate to 1e-3 in absolute terms."""
    from KDEpy.TreeKDE import TreeKDE

    rng = np.random.default_rng(0)
    data = rng.normal(0, 2, 200)
    grid = np.linspace(-8, 8, 2**12)
    bw = 1.0
    y = TreeKDE(kernel="gaussian", bw=bw).fit(data).evaluate(grid)
    z = (grid[:, None] - data[None, :]) / bw
    ref = np.exp(-0.5 * z * z).sum(axis=1) / (len(data) * bw * np.sqrt(2 * np.pi))
    assert np.max(np.abs(y - ref)) < 1e-3


if __name__ == "__main__":
    # --durations=10  <- May be used to show potentially slow tests
    pytest.main(args=[".", "--doctest-modules", "-v"])
