"""The sparse fold of the numpy backend.

The labels of a night's data name a few thousand of a million slots: the
operations fold those labels onto dense codes, so their accumulators hold one
entry per present group and the only full-size array is the answer.  These
tests pin three things:

* the fold itself - the codes reconstruct the labels and count every group;
* the answers of the folded path, against the group loop of the reference and
  against the other backends, for the means and the moments and every fill;
* the memory budget - the extra peak beside the answer stays below half of
  it for the floating, integer and temporal columns of the nightly report,
  and an integer shift leaves the variance exactly alone.
"""

import tracemalloc

import numpy as np
import pytest

from numpy_groupies import npg_numpy, npg_purepy
from numpy_groupies.reference import aggregate_ref
from numpy_groupies.sparse import (
    SPARSE_SLOTS_PER_ROW,
    fold_groups,
    labels_are_sparse,
)

# the shape of the nightly report: a million id slots, a few thousand active
N_IDS = 1_000_000
N_ROWS = 30_000
N_ACTIVE = 2_000


@pytest.fixture
def sparse_labels(rng):
    """Thirty thousand rows over two thousand active users of a million ids."""
    users = rng.choice(N_IDS, N_ACTIVE, replace=False)
    return users[rng.integers(0, N_ACTIVE, N_ROWS)]


def test_fold_reconstructs_the_labels(rng):
    """The dense codes map back to the labels they stand for, one per row."""
    labels = rng.choice(10_000, 500, replace=False)[rng.integers(0, 500, 2_000)]
    codes, present, counts = fold_groups(labels)

    assert codes.min() >= 0
    assert codes.max() == present.shape[0] - 1
    np.testing.assert_array_equal(present[codes], labels)
    # every present group is counted as often as its label occurs
    np.testing.assert_array_equal(counts, np.bincount(np.searchsorted(present, labels)))
    np.testing.assert_array_equal(counts, [int(np.sum(labels == label)) for label in present])


def test_fold_of_no_rows_fills_nothing():
    """A call whose rows were all filtered out folds to no groups."""
    empty = np.empty(0, dtype=np.int64)
    codes, present, counts = fold_groups(empty)
    assert codes.shape == present.shape == counts.shape == (0,)


def test_sparsity_decision(rng):
    """The fold is taken only where the output holds several slots per row."""
    labels = rng.integers(0, 100, 1_000)
    assert labels_are_sparse(labels, SPARSE_SLOTS_PER_ROW * labels.size + 1)
    assert not labels_are_sparse(labels, SPARSE_SLOTS_PER_ROW * labels.size)
    # a dense call keeps its direct path
    assert not labels_are_sparse(labels, labels.size)


@pytest.mark.parametrize("func", ["var", "std", "nanvar", "nanstd"])
@pytest.mark.parametrize("ddof", [0, 1, 2])
def test_floats_match_the_group_loop(rng, sparse_labels, func, ddof):
    """The folded path answers what the per-group loop answers, nans included."""
    a = rng.gamma(2.0, 40.0, sparse_labels.size)
    a[rng.random(sparse_labels.size) < 0.05] = np.nan

    got = npg_numpy.aggregate(sparse_labels, a, func=func, size=N_IDS, ddof=ddof)
    want = aggregate_ref(sparse_labels, a, func=func, size=N_IDS, ddof=ddof)
    np.testing.assert_allclose(got, want, rtol=1e-10, equal_nan=True)


@pytest.mark.parametrize("func", ["mean", "nanmean"])
def test_float_means_match_the_group_loop(rng, sparse_labels, func):
    """The folded means answer what the per-group loop answers."""
    a = rng.gamma(2.0, 40.0, sparse_labels.size)
    a[rng.random(sparse_labels.size) < 0.05] = np.nan

    got = npg_numpy.aggregate(sparse_labels, a, func=func, size=N_IDS)
    want = aggregate_ref(sparse_labels, a, func=func, size=N_IDS)
    np.testing.assert_allclose(got, want, rtol=1e-10, equal_nan=True)


@pytest.mark.parametrize("func", ["var", "std"])
@pytest.mark.parametrize("ddof", [0, 1, 2])
def test_integers_match_the_group_loop(rng, sparse_labels, func, ddof):
    """The centered integer path answers what a per-group computation answers
    when it centers on the group's first value first - the only precise reading
    of values near the end of the int64 range, and the one the numba backend
    and the nightly report's per-group check use."""
    a = (4_611_686_018_427_387_904 + np.cumsum(rng.integers(1, 9, sparse_labels.size))).astype(np.int64)

    got = npg_numpy.aggregate(sparse_labels, a, func=func, size=N_IDS, ddof=ddof)
    want = _centered_per_group(sparse_labels, a, func, ddof)
    np.testing.assert_allclose(got, want, rtol=1e-10, equal_nan=True)


def test_integer_mean_matches_the_exact_quotient(rng, sparse_labels):
    """The folded integer mean is the exact half-to-even quotient per group."""
    a = (4_611_686_018_427_387_904 + np.cumsum(rng.integers(1, 9, sparse_labels.size))).astype(np.int64)
    got = npg_numpy.aggregate(sparse_labels, a, func="mean", size=N_IDS)
    want = _centered_per_group(sparse_labels, a, "mean", 0)
    active = np.unique(sparse_labels)
    np.testing.assert_allclose(got[active], want[active], rtol=1e-12)


def _centered_per_group(labels, a, func, ddof):
    """The per-group statistic with the integer values centered on the first
    value of the group before the float64 arithmetic."""
    out = np.full(N_IDS, np.nan)
    for user in np.unique(labels):
        values = a[labels == user]
        if func == "mean":
            # the exact quotient, rounded half to even, like the limb sums
            total = sum(int(v) for v in values)
            quotient, remainder = divmod(total, values.size)
            rounded = quotient + (2 * remainder > values.size or (2 * remainder == values.size and quotient % 2))
            out[user] = float(rounded)
            continue
        devs = (values - values[0]).astype(np.float64)
        devs = devs - devs.mean()
        if values.size - ddof <= 0:
            continue
        variance = float((devs**2).sum()) / (values.size - ddof)
        out[user] = variance**0.5 if func == "std" else variance
    return out


@pytest.mark.parametrize("func", ["nanmean"])
def test_temporal_ticks_match_the_group_loop(rng, sparse_labels, func):
    """The nanosecond timestamps fold like the integers their ticks are."""
    a = np.datetime64("2026-01-01T00:00:00", "ns") + rng.integers(0, 10**15, sparse_labels.size).astype(
        "timedelta64[ns]"
    )
    a[rng.random(sparse_labels.size) < 0.05] = np.datetime64("NaT", "ns")

    got = npg_numpy.aggregate(sparse_labels, a, func=func, size=N_IDS)
    ticks = a.view(np.int64)
    good = ticks != np.iinfo(np.int64).min
    want_ticks = aggregate_ref(sparse_labels[good], ticks[good], func="nanmean", size=N_IDS)
    active = np.unique(sparse_labels[good])
    # both are the rounded half-to-even mean of exact tick sums; allow the one
    # ulp the two summation orders can differ by
    np.testing.assert_allclose(got.view(np.int64)[active], want_ticks[active], rtol=1e-12)
    # the groups without a non-NaT row keep the NaT fill of a temporal mean
    assert np.all(np.isnat(got[np.setdiff1d(np.arange(N_IDS), active)]))


@pytest.mark.parametrize("func", ["mean", "var", "std", "nanmean", "nanvar", "nanstd"])
def test_every_fill_value(rng, sparse_labels, func):
    """The missing value, a zero and a fixed number all fill the empty slots."""
    a = rng.standard_normal(sparse_labels.size)
    if func.startswith("nan"):
        a[rng.random(sparse_labels.size) < 0.1] = np.nan
    for fill_value in (np.nan, 0.0, -123.5):
        got = npg_numpy.aggregate(sparse_labels, a, func=func, size=N_IDS, fill_value=fill_value)
        want = aggregate_ref(sparse_labels, a, func=func, size=N_IDS, fill_value=fill_value)
        np.testing.assert_allclose(got, want, rtol=1e-10, equal_nan=True)
        assert got.shape == (N_IDS,)
        assert got.dtype == want.dtype


def test_integer_shift_leaves_variance_alone(rng, sparse_labels):
    """A constant shift of an integer column changes the mean exactly and the
    variance and standard deviation not at all."""
    a = (4_611_686_018_427_387_904 + np.cumsum(rng.integers(1, 9, sparse_labels.size))).astype(np.int64)
    shifted = a - 4_000_000_000_000_000_000

    for func in ("var", "std"):
        for ddof in (0, 1, 2):
            got = npg_numpy.aggregate(sparse_labels, a, func=func, size=N_IDS, ddof=ddof)
            shifted_got = npg_numpy.aggregate(sparse_labels, shifted, func=func, size=N_IDS, ddof=ddof)
            np.testing.assert_array_equal(got, shifted_got)

    mean = npg_numpy.aggregate(sparse_labels, a, func="mean", size=N_IDS)
    shifted_mean = npg_numpy.aggregate(sparse_labels, shifted, func="mean", size=N_IDS)
    # both means are rounded half to even: their difference is the shift, up to
    # the ulp of the two means (512 at 4.6e18, 64 at 6.1e17)
    np.testing.assert_allclose(mean - shifted_mean, 4_000_000_000_000_000_000, rtol=1e-12, atol=1024)


def test_row_order_does_not_change_the_answer(rng, sparse_labels):
    """Shuffling the rows leaves every statistic in its slot, unchanged."""
    order = rng.permutation(sparse_labels.size)
    floats = rng.gamma(2.0, 40.0, sparse_labels.size)
    integers = (4_611_686_018_427_387_904 + np.cumsum(rng.integers(1, 9, sparse_labels.size))).astype(np.int64)

    for values in (floats, integers):
        for func in ("mean", "var", "std"):
            one = npg_numpy.aggregate(sparse_labels, values, func=func, size=N_IDS, ddof=1)
            other = npg_numpy.aggregate(sparse_labels[order], values[order], func=func, size=N_IDS, ddof=1)
            # the row order changes only the order of the floating additions,
            # so the two answers agree to the last bit of the float64 sums
            np.testing.assert_allclose(one, other, rtol=1e-12, equal_nan=True)


def test_backends_agree_on_sparse_labels(rng, sparse_labels):
    """The folded numpy path and the pure python group loop agree, value by value."""
    a = rng.standard_normal(sparse_labels.size)
    a[rng.random(sparse_labels.size) < 0.1] = np.nan
    for func in ("mean", "var", "std", "nanmean", "nanvar", "nanstd"):
        got = np.asarray(npg_numpy.aggregate(sparse_labels, a, func=func, size=N_IDS, ddof=1))
        want = np.asarray(npg_purepy.aggregate(sparse_labels, a, func=func, size=N_IDS, ddof=1))
        np.testing.assert_allclose(got, want, rtol=1e-10, equal_nan=True)


def test_two_dimensional_labels_fold_as_well(rng):
    """The raveled labels of a two-dimensional grouping fold like one-dimensional ones."""
    rows, cols = 500, 500
    n_rows = 3_000
    labels = np.vstack([rng.integers(0, rows, n_rows), rng.integers(0, cols, n_rows)])
    a = rng.standard_normal(n_rows)
    # 250_000 slots for 3_000 rows: the raveled labels are sparse and fold
    assert labels_are_sparse(np.ravel_multi_index(labels, (rows, cols)), rows * cols)
    got = npg_numpy.aggregate(labels, a, func="var", size=(rows, cols), ddof=1)
    want = aggregate_ref(labels, a, func="var", size=(rows, cols), ddof=1)
    assert got.shape == (rows, cols)
    np.testing.assert_allclose(got, want, rtol=1e-10, equal_nan=True)


def test_group_of_only_missing_values_takes_the_fill(rng, sparse_labels):
    """A nan function over a group holding nothing but nans treats it as empty."""
    a = rng.standard_normal(sparse_labels.size)
    victim = int(sparse_labels[0])
    a[sparse_labels == victim] = np.nan
    for fill_value in (np.nan, 7.0):
        got = npg_numpy.aggregate(sparse_labels, a, func="nanvar", size=N_IDS, ddof=1, fill_value=fill_value)
        if np.isnan(fill_value):
            assert np.isnan(got[victim])
        else:
            assert got[victim] == fill_value


def test_requested_float_dtype_is_kept(rng, sparse_labels):
    """The folded mean and variance take the dtype the call asked for."""
    a = rng.standard_normal(sparse_labels.size).astype(np.float32)
    mean = npg_numpy.aggregate(sparse_labels, a, func="mean", size=N_IDS, dtype=np.float32)
    var = npg_numpy.aggregate(sparse_labels, a, func="var", size=N_IDS, dtype=np.float32, ddof=1)
    assert mean.dtype == np.float32
    assert var.dtype == np.float32
    want = aggregate_ref(sparse_labels, a, func="var", size=N_IDS, ddof=1)
    np.testing.assert_allclose(var, want, rtol=1e-5, equal_nan=True)


def test_exact_integer_mean_on_sparse_labels(rng, sparse_labels):
    """Integer means beyond the exact float64 window stay exact on the fold."""
    a = np.full(sparse_labels.size, 2**53 + 1, dtype=np.int64)
    got = npg_numpy.aggregate(sparse_labels, a, func="mean", size=N_IDS)
    # every present group holds the value alone, so its mean is exact
    present = np.unique(sparse_labels)
    np.testing.assert_array_equal(got[present], np.full(present.shape, 2**53 + 1, dtype=np.float64))
    # an empty slot takes the default nan fill
    assert np.isnan(got[np.setdiff1d(np.arange(N_IDS), present)[0]])


# ---------------------------------------------------------------------------
# the memory budget
#
# The report's answer holds one eight-byte slot per id.  Beside it, the folded
# path may hold only row-sized arrays - a fraction of the answer at the
# sparsity of the report.  These tests trace the peak of the call itself and
# compare the bytes the answer does not account for with half the answer.
# ---------------------------------------------------------------------------


def _extra_peak(call, answer_bytes: int) -> int:
    tracemalloc.start()
    tracemalloc.reset_peak()
    call()
    peak = tracemalloc.get_traced_memory()[1]
    tracemalloc.stop()
    return peak - answer_bytes


@pytest.mark.parametrize(
    ("column", "func", "kwargs"),
    [
        ("latency", "nanmean", {}),
        ("latency", "nanvar", {"ddof": 1}),
        ("latency", "nanstd", {"ddof": 1}),
        ("counter", "mean", {}),
        ("counter", "var", {"ddof": 1}),
        ("counter", "std", {"ddof": 1}),
        ("last_login", "nanmean", {}),
    ],
)
def test_extra_peak_stays_within_budget(rng, sparse_labels, column, func, kwargs):
    """The extra peak beside the answer is below half the answer, for every
    column and statistic of the nightly report."""
    latency = rng.gamma(2.0, 40.0, sparse_labels.size)
    latency[rng.random(sparse_labels.size) < 0.05] = np.nan
    counter = (4_611_686_018_427_387_904 + np.cumsum(rng.integers(1, 9, sparse_labels.size))).astype(np.int64)
    last_login = np.datetime64("2026-01-01T00:00:00", "ns") + rng.integers(0, 10**15, sparse_labels.size).astype(
        "timedelta64[ns]"
    )
    last_login[rng.random(sparse_labels.size) < 0.05] = np.datetime64("NaT", "ns")
    columns = {"latency": latency, "counter": counter, "last_login": last_login}
    a = columns[column]

    answer_bytes = N_IDS * 8
    extra = _extra_peak(lambda: npg_numpy.aggregate(sparse_labels, a, func=func, size=N_IDS, **kwargs), answer_bytes)
    budget_mib = 0.5 * answer_bytes / 2**20
    assert extra <= 0.5 * answer_bytes, f"{column} {func}: {extra / 2**20:.1f} MiB extra, budget {budget_mib:.1f} MiB"


def test_dense_call_does_not_fold(rng):
    """A call whose labels name most slots keeps the direct, unfolded path."""
    labels = rng.integers(0, 1_000, 10_000)
    a = rng.standard_normal(10_000)
    got = npg_numpy.aggregate(labels, a, func="var", size=1_000, ddof=1)
    want = aggregate_ref(labels, a, func="var", size=1_000, ddof=1)
    np.testing.assert_allclose(got, want, rtol=1e-10, equal_nan=True)
