"""The averaging operations of the numpy implementation: the mean, the variance,
the standard deviation and the trapezoidal integration."""

from typing import cast

import numpy as np
import numpy.typing as npt

from numpy_groupies.dtypes import is_complex_input
from numpy_groupies.exact import exact_integer_group_mean
from numpy_groupies.npg_numpy.ops.reductions import first_op
from numpy_groupies.sparse import fold_groups, labels_are_sparse, scatter_groups, sparse_exact_integer_mean
from numpy_groupies.typing import AScalar
from numpy_groupies.validation import (
    EXACT_FLOAT64_INTEGER_LIMIT,
    MOMENTS_NOT_FOR_COMPLEX,
    check_integer_mean_overflow,
    check_integer_variance_span_overflow,
    is_scalar_input,
)


def mean_op(
    group_idx: npt.NDArray[np.integer],
    a: npt.NDArray[np.number],
    size: int,
    fill_value: AScalar,
    dtype: npt.DTypeLike | None = np.dtype(np.float64),
) -> npt.NDArray[np.inexact]:
    if is_scalar_input(a):
        raise ValueError("cannot take mean with scalar a")
    if a.dtype.kind in "iu" and a.size:
        # the sums go through float64, which rounds once the integer sums
        # leave the +/-2**53 window - the limb sums answer the mean exactly
        # instead, in the dtype the caller asks for
        bound = max(int(a.max()), -int(a.min()))
        if a.size * bound > EXACT_FLOAT64_INTEGER_LIMIT:
            if labels_are_sparse(group_idx, size):
                # the limb sums accumulate per output slot, so fold the
                # labels first and keep the full-size array for the answer
                return cast(
                    "npt.NDArray[np.inexact]",
                    sparse_exact_integer_mean(
                        group_idx,
                        cast("npt.NDArray[np.integer]", a),
                        size,
                        fill_value,
                        np.dtype(dtype),
                    ),
                )
            return cast(
                "npt.NDArray[np.inexact]",
                exact_integer_group_mean(
                    group_idx,
                    cast("npt.NDArray[np.integer]", a),
                    size,
                    fill_value,
                    np.dtype(dtype),
                ),
            )
    if labels_are_sparse(group_idx, size) and not is_complex_input(a):
        # sparse labels: fold them onto dense codes, so the sums hold one
        # accumulator per present group and not one per empty slot - the
        # full-size array of the call is the answer itself
        codes, present, counts = fold_groups(group_idx)
        sums = np.bincount(
            codes,
            weights=cast("npt.NDArray[np.integer] | npt.NDArray[np.floating] | npt.NDArray[np.bool_]", a),
            minlength=present.shape[0],
        )
        with np.errstate(divide="ignore", invalid="ignore"):
            dense = sums / counts
        del sums, codes, counts
        # take the result dtype while the result is still group-sized, so the
        # one full-size array the scatter allocates already has it
        dense = dense.astype(np.dtype(dtype), copy=False)
        ret = scatter_groups(cast("npt.NDArray[np.generic]", dense), present, size, fill_value)
        return cast("npt.NDArray[np.inexact]", ret)

    counts = np.bincount(group_idx, minlength=size)
    if is_complex_input(a):
        # np.bincount takes no complex weights - the floating views of the real
        # and imaginary parts are accumulated separately instead
        sums = np.empty(size, dtype=dtype)
        sums.real = np.bincount(group_idx, weights=cast("npt.NDArray[np.floating]", a.real), minlength=size)
        sums.imag = np.bincount(group_idx, weights=cast("npt.NDArray[np.floating]", a.imag), minlength=size)
    else:
        sums = np.bincount(
            group_idx,
            weights=cast("npt.NDArray[np.integer] | npt.NDArray[np.floating] | npt.NDArray[np.bool_]", a),
            minlength=size,
        )

    with np.errstate(divide="ignore", invalid="ignore"):
        ret = sums / counts
    if not np.isnan(fill_value):
        ret[counts == 0] = fill_value
    return ret.astype(dtype, copy=False)


def _central_moments(
    group_idx: npt.NDArray[np.integer],
    a: npt.NDArray[np.number],
    size: int,
) -> tuple[npt.NDArray[np.intp], npt.NDArray[np.floating], npt.NDArray[np.floating], npt.NDArray[np.floating]]:
    """The counts and the sums of the squared, cubed and fourth powers of the
    deviations of every group from their mean, centered on the group's first
    value and re-centered on the mean - the moments of the raw values would
    cancel each other out.
    """
    counts = np.bincount(group_idx, minlength=size)
    origins = first_op(group_idx, a, size, 0, dtype=a.dtype)
    # narrow-integer deviations wrap in their dtype (0 against an origin of
    # 3 is a 253 there) - the arithmetic runs in float64, where no value of
    # the input can lose its sign
    devs = a.astype(np.float64, copy=False) - origins[group_idx].astype(np.float64, copy=False)
    with np.errstate(divide="ignore", invalid="ignore"):
        means = (
            np.bincount(
                group_idx,
                weights=cast("npt.NDArray[np.integer] | npt.NDArray[np.floating] | npt.NDArray[np.bool_]", devs),
                minlength=size,
            )
            / counts
        )
    devs = devs - means[group_idx]
    # bincount takes floats as weights, the signature only says generic -
    # numpy 2.4 types the result int, 2.5 float; floats either way.
    s2 = cast(
        "npt.NDArray[np.floating]",
        np.bincount(
            group_idx, weights=cast("npt.NDArray[np.integer] | npt.NDArray[np.floating]", devs * devs), minlength=size
        ),
    )
    s3 = cast(
        "npt.NDArray[np.floating]",
        np.bincount(
            group_idx,
            weights=cast("npt.NDArray[np.integer] | npt.NDArray[np.floating]", devs * devs * devs),
            minlength=size,
        ),
    )
    s4 = cast(
        "npt.NDArray[np.floating]",
        np.bincount(
            group_idx,
            weights=cast("npt.NDArray[np.integer] | npt.NDArray[np.floating]", devs * devs * devs * devs),
            minlength=size,
        ),
    )
    return counts, s2, s3, s4


def skew_op(
    group_idx: npt.NDArray[np.integer],
    a: npt.NDArray[np.number],
    size: int,
    fill_value: AScalar,
    dtype: npt.DTypeLike | None = np.dtype(np.float64),
) -> npt.NDArray[np.floating]:
    """The skewness of the values of every group, pandas-corrected for size."""
    if is_complex_input(a):
        # the moments of the complex deviations are complex, their ratio
        # meaningless
        raise TypeError(MOMENTS_NOT_FOR_COMPLEX)
    if a.dtype.kind in "iu" and a.size:
        # the cubes leave the exact float64 window - refuse, not round
        bound = max(int(a.max()), -int(a.min()))
        check_integer_mean_overflow(a.size, bound)
    counts, s2, s3, _ = _central_moments(group_idx, a, size)
    present = counts > 0
    enough = present & (counts >= 3)
    with np.errstate(divide="ignore", invalid="ignore"):
        n = counts.astype(np.float64)
        values = n * np.sqrt(n - 1) / (n - 2) * s3 / s2**1.5
    # a group without spread answers zero, pandas-corrected
    values = np.where(enough & (s2 == 0), 0.0, values)
    values = np.where(enough, values, np.nan)
    ret = np.full(size, fill_value, dtype=np.float64)
    ret[present] = values[present]
    return ret.astype(dtype, copy=False)


def kurt_op(
    group_idx: npt.NDArray[np.integer],
    a: npt.NDArray[np.number],
    size: int,
    fill_value: AScalar,
    dtype: npt.DTypeLike | None = np.dtype(np.float64),
) -> npt.NDArray[np.floating]:
    """The excess kurtosis of the values of every group, pandas-corrected."""
    if is_complex_input(a):
        raise TypeError(MOMENTS_NOT_FOR_COMPLEX)
    if a.dtype.kind in "iu" and a.size:
        bound = max(int(a.max()), -int(a.min()))
        check_integer_mean_overflow(a.size, bound)
    counts, s2, _, s4 = _central_moments(group_idx, a, size)
    present = counts > 0
    enough = present & (counts >= 4)
    with np.errstate(divide="ignore", invalid="ignore"):
        n = counts.astype(np.float64)
        values = n * (n + 1) * (n - 1) * s4 / ((n - 2) * (n - 3) * s2**2) - 3 * (n - 1) ** 2 / ((n - 2) * (n - 3))
    values = np.where(enough & (s2 == 0), 0.0, values)
    values = np.where(enough, values, np.nan)
    ret = np.full(size, fill_value, dtype=np.float64)
    ret[present] = values[present]
    return ret.astype(dtype, copy=False)


def _integer_deviations(
    group_idx: npt.NDArray[np.integer],
    a: npt.NDArray[np.integer],
    size: int,
) -> npt.NDArray[np.floating]:
    """Every value as the exact deviation from the first value of its group,
    carried in float64.

    The integer values may sit near the end of the int64 range while the
    differences within a group are only a few units: cast to float64 raw, the
    common offset rounds those differences away.  Centered on the group's
    first value in integer arithmetic first - the way the numba backend and
    the per-group reference do it - the deviations stay exact, so a shift of
    the whole column changes nothing and the row order cannot change the
    spread.  A span wider than the signed 64-bit range cannot be centered and
    is refused instead of wrapped.
    """
    low = int(a.min())
    high = int(a.max())
    check_integer_variance_span_overflow(low, high)
    origins = first_op(group_idx, a, size, 0, dtype=a.dtype)
    if a.dtype == np.dtype(np.uint64):
        # uint64 subtraction wraps modulo 2**64, the exact two's
        # complement deviation while |deviation| < 2**63 (the span
        # check above) - reinterpret the bits instead of a rounding cast
        return cast("npt.NDArray[np.floating]", (a - origins[group_idx]).astype(np.int64).astype(np.float64))
    return cast(
        "npt.NDArray[np.floating]",
        (a.astype(np.int64) - origins.astype(np.int64)[group_idx]).astype(np.float64),
    )


def _integer_deviations_on_codes(
    codes: npt.NDArray[np.intp],
    n_groups: int,
    a: npt.NDArray[np.integer],
) -> npt.NDArray[np.floating]:
    """The group-centered deviations on dense codes: the origins hold one
    entry per present group, so no array of the size of the sparse output is
    allocated.  The arithmetic is the one of :func:`_integer_deviations`."""
    check_integer_variance_span_overflow(int(a.min()), int(a.max()))
    origins = first_op(codes, a, n_groups, 0, dtype=a.dtype)
    if a.dtype == np.dtype(np.uint64):
        return cast("npt.NDArray[np.floating]", (a - origins[codes]).astype(np.int64).astype(np.float64))
    return cast(
        "npt.NDArray[np.floating]",
        (a.astype(np.int64) - origins.astype(np.int64)[codes]).astype(np.float64),
    )


def _sparse_variance(
    codes: npt.NDArray[np.intp],
    present: npt.NDArray[np.integer],
    counts: npt.NDArray[np.intp],
    deviations: npt.NDArray[np.floating],
    size: int,
    fill_value: AScalar,
    dtype: np.dtype,
    sqrt: bool,
    ddof: int,
) -> npt.NDArray[np.floating]:
    """The variance (or standard deviation) on the dense codes of sparse
    labels, scattered back into the sparse answer.

    Two per-group sum passes over row-sized arrays and group-sized
    accumulators: the mean of the deviations, then the sum of the squared
    deviations from it.  Nothing is allocated at the size of the output but
    the answer itself.
    """
    n_groups = present.shape[0]
    with np.errstate(divide="ignore", invalid="ignore"):
        means = np.bincount(codes, weights=deviations, minlength=n_groups) / counts
    centered = deviations - means[codes]
    del means
    squared = centered * centered
    s2 = cast(
        "npt.NDArray[np.floating]",
        np.bincount(
            codes,
            weights=cast("npt.NDArray[np.integer] | npt.NDArray[np.floating]", squared),
            minlength=n_groups,
        ),
    )
    del squared, centered
    # no degrees of freedom - the group takes the fill value, like a
    # nan-poisoned one
    answerable = (counts > 0) & (counts > ddof)
    divisor = np.where(answerable, counts - ddof, 0)
    with np.errstate(divide="ignore", invalid="ignore"):
        dense = s2 / divisor
    del s2, divisor, codes, counts
    if sqrt:
        dense = np.sqrt(dense)  # this is now std not var
    # the fill is set after the square root, which would turn a negative one
    # into a nan
    dense[~answerable] = fill_value
    # take the result dtype while the result is still group-sized, so the one
    # full-size array the scatter allocates already has it
    dense = dense.astype(dtype, copy=False)
    ret = scatter_groups(cast("npt.NDArray[np.generic]", dense), present, size, fill_value)
    return cast("npt.NDArray[np.floating]", ret)


def var_op(
    group_idx: npt.NDArray[np.integer],
    a: npt.NDArray[np.integer] | npt.NDArray[np.floating] | npt.NDArray[np.bool_],
    size: int,
    fill_value: AScalar,
    dtype: npt.DTypeLike | None = np.dtype(np.float64),
    sqrt: bool = False,
    ddof: int = 0,
) -> npt.NDArray[np.floating]:
    if is_scalar_input(a):
        raise ValueError("cannot take variance with scalar a")
    if is_complex_input(a):
        return _complex_variance(group_idx, a, size, fill_value, dtype, sqrt, ddof)
    if labels_are_sparse(group_idx, size):
        # fold the labels before any per-group array is allocated, so the
        # origins and the accumulators hold one entry per present group
        codes, present, dense_counts = fold_groups(group_idx)
        if a.dtype.kind in "iu" and a.size:
            # center on the first value of every group in integer arithmetic
            # while the values are still integers, so the common offset
            # cannot be rounded away by the float64 cast
            values = _integer_deviations_on_codes(codes, present.shape[0], cast("npt.NDArray[np.integer]", a))
        else:
            values = cast("npt.NDArray[np.floating]", a)
        return _sparse_variance(codes, present, dense_counts, values, size, fill_value, np.dtype(dtype), sqrt, ddof)
    if a.dtype.kind in "iu" and a.size:
        # center on the first value of every group in integer arithmetic,
        # before the float64 cast can round the common offset away
        a = _integer_deviations(group_idx, cast("npt.NDArray[np.integer]", a), size)
    return _dense_variance(group_idx, a, size, fill_value, dtype, sqrt, ddof)


def _dense_variance(
    group_idx: npt.NDArray[np.integer],
    a: npt.NDArray[np.number],
    size: int,
    fill_value: AScalar,
    dtype: npt.DTypeLike,
    sqrt: bool,
    ddof: int,
) -> npt.NDArray[np.floating]:
    """The direct path: one accumulator per output slot, for labels that name
    most of the slots."""
    counts = np.bincount(group_idx, minlength=size)
    sums = np.bincount(
        group_idx,
        weights=cast("npt.NDArray[np.integer] | npt.NDArray[np.floating] | npt.NDArray[np.bool_]", a),
        minlength=size,
    )
    # no degrees of freedom - the group takes the fill value, like a
    # nan-poisoned one
    answerable = (counts > 0) & (counts > ddof)
    with np.errstate(divide="ignore", invalid="ignore"):
        means = sums / counts
        counts = np.where(answerable, counts - ddof, 0)
        devs = a - means[group_idx]
        devs_sq = devs
        devs_sq *= devs
        ret = np.bincount(group_idx, devs_sq, minlength=size) / counts
    if sqrt:
        ret = np.sqrt(ret)  # this is now std not var
    # no degrees of freedom: the division leaves an inf or nan behind, and
    # the fill is set after the square root, which would turn a negative one
    # into a nan
    ret[~answerable] = fill_value
    return ret.astype(dtype, copy=False)


def _complex_variance(
    group_idx: npt.NDArray[np.integer],
    a: npt.NDArray[np.number],
    size: int,
    fill_value: AScalar,
    dtype: npt.DTypeLike,
    sqrt: bool,
    ddof: int,
) -> npt.NDArray[np.floating]:
    """The variance of complex values: the sum of the squared magnitudes of
    the real and imaginary deviations, a real result like ``np.var``."""
    counts = np.bincount(group_idx, minlength=size)
    # np.bincount takes no complex weights - the floating views of the real
    # and imaginary parts are accumulated separately
    sums = np.bincount(group_idx, weights=cast("npt.NDArray[np.floating]", a.real), minlength=size)
    sums = sums + 1j * np.bincount(group_idx, weights=cast("npt.NDArray[np.floating]", a.imag), minlength=size)
    answerable = (counts > 0) & (counts > ddof)
    with np.errstate(divide="ignore", invalid="ignore"):
        means = sums / counts
        counts = np.where(answerable, counts - ddof, 0)
        devs = a - means[group_idx]
        # |dev|^2 is real, so the result is real like np.var
        devs_sq = devs.real**2
        devs_sq += devs.imag**2
        ret = np.bincount(group_idx, devs_sq, minlength=size) / counts
    if sqrt:
        ret = np.sqrt(ret)
    ret[~answerable] = fill_value
    return ret.astype(dtype, copy=False)


def std_op(
    group_idx: npt.NDArray[np.integer],
    a: npt.NDArray[np.number],
    size: int,
    fill_value: AScalar,
    dtype: npt.DTypeLike | None = np.dtype(np.float64),
    ddof: int = 0,
) -> npt.NDArray[np.floating]:
    return var_op(group_idx, a, size, fill_value, dtype=dtype, sqrt=True, ddof=ddof)


# the operations of the module by the name of their function: the table the
# backend is put together from
OPS = {
    "mean": mean_op,
    "std": std_op,
    "var": var_op,
    "skew": skew_op,
    "kurt": kurt_op,
}
