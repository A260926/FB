"""The dense fold of sparse group labels.

The aggregations hold one slot per group, and the labels of a night's data
name only a few thousand of a million slots: the groups are sparse.  A
``bincount`` over those labels still allocates one accumulator per slot, and
the moment operations do that several times over, so a call can hold three to
ten answers' worth of scratch beside the answer - most of it never touched.

The fold here goes the other way: the labels that occur are compressed to
dense codes, one per group that is actually present, and the operation runs
on the dense codes.  The per-group accumulators then have one entry per
present group, and the result is scattered back into the sparse answer.

The fold is taken only where the labels are genuinely sparse - the output
holds several slots per input row - so every folded array is a fraction of
the answer even before the answer exists.  The present labels come out of a
sort of the labels alone, which allocates row-sized arrays, never a
slot-sized one: a counting pass over a million slots would by itself hold as
much as the answer, which is the allocation the fold is here to avoid.  The
dense case - about as many groups as rows, or more - keeps its direct path.
"""

from typing import Any, NamedTuple, cast

import numpy as np
import numpy.typing as npt

from numpy_groupies.exact import exact_integer_group_mean

# a fold needs the output to hold several slots per input row: every array of
# the folded path then stays below a fraction of the answer, so the extra peak
# beside the answer stays within its memory budget.  At the threshold the
# moment path holds fewer than eight row-sized arrays at once (8n bytes
# each), against an answer of 32n slots of 8 bytes - about a quarter of it.
# A dense call (about one slot per row, or fewer) never folds and keeps its
# direct path.
SPARSE_SLOTS_PER_ROW = 32


class DenseGroups(NamedTuple):
    """The sparse labels folded onto dense codes.

    ``codes`` holds the dense group of every input row, ``present`` the sparse
    label every code stands for (``present[codes]`` reconstructs the labels),
    ``counts`` the number of rows of every dense group, counted in the sorted
    order of the labels.
    """

    codes: npt.NDArray[np.intp]
    present: npt.NDArray[np.integer]
    counts: npt.NDArray[np.intp]


def labels_are_sparse(group_idx: npt.NDArray[np.integer], size: int) -> bool:
    """Whether the labels leave enough slots empty to justify the fold.

    The output has to hold several slots per input row for the folded
    accumulators to come out smaller than the full-size ones they replace.
    """
    return size > SPARSE_SLOTS_PER_ROW * int(group_idx.size)


def fold_groups(group_idx: npt.NDArray[np.integer]) -> DenseGroups:
    """Compress the labels into dense codes of the groups that are present.

    The labels are sorted (a row-sized allocation, never a slot-sized one),
    the present labels are the runs of the sorted copy, and the code of every
    row is the rank of its label among them.  No dict and no array of the
    size of the output.
    """
    sorted_labels = np.sort(group_idx)
    if group_idx.size == 0:
        # every row was a missing value and got filtered out: no group is
        # present, and the scatter fills every slot with the fill value
        present = sorted_labels
        codes = np.empty(0, dtype=np.intp)
        counts = np.empty(0, dtype=np.intp)
        return DenseGroups(codes, cast("npt.NDArray[np.integer]", present), counts)
    is_new = np.empty(group_idx.shape, dtype=np.bool_)
    is_new[0] = True
    np.not_equal(sorted_labels[1:], sorted_labels[:-1], out=is_new[1:])
    present = sorted_labels[is_new]
    del sorted_labels, is_new
    # every label occurs, so the insertion point of a label is the rank of
    # its run - the codes are dense and in bounds without a slot-sized map
    codes = np.searchsorted(present, group_idx).astype(np.intp, copy=False)
    counts = np.bincount(codes, minlength=present.shape[0])
    return DenseGroups(codes, cast("npt.NDArray[np.integer]", present), counts)


def scatter_groups(
    dense: npt.NDArray[np.generic],
    present: npt.NDArray[np.integer],
    size: int,
    fill_value: object,
) -> npt.NDArray[np.generic]:
    """Scatter the dense per-group result back into one slot per sparse label.

    The slots no label named take the fill value.  The answer is allocated at
    its full size here, once, and written into - the operation held no
    full-size accumulator of its own.
    """
    ret = np.full(size, fill_value, dtype=dense.dtype)
    ret[present] = dense
    return cast("npt.NDArray[np.generic]", ret)


def sparse_exact_integer_mean(
    group_idx: npt.NDArray[np.integer],
    a: npt.NDArray[np.integer],
    size: int,
    fill_value: object,
    dtype: np.dtype,
) -> npt.NDArray[Any]:
    """The exact per-group mean of integer values on sparse labels.

    The limb sums of :func:`~numpy_groupies.exact.exact_integer_group_mean`
    keep the totals exact where a float64 sum would round, but every limb
    accumulates over the full output, so a sparse call holds several
    full-size arrays.  The labels are folded onto dense codes first, the
    exact mean is computed for the present groups alone, and the result is
    scattered back with the fill in every empty slot.
    """
    folded = fold_groups(group_idx)
    if folded.codes.size == 0:
        # every row was a missing value and got filtered out: no group is
        # present, so the answer is the fill value in every slot - an integer
        # answer cannot hold the nan default, so it takes zero, the default
        # the exact mean uses for its own empty groups
        if np.issubdtype(dtype, np.integer) and isinstance(fill_value, float) and fill_value != fill_value:
            fill_value = 0
        return cast("npt.NDArray[Any]", np.full(size, fill_value, dtype=dtype))
    dense = exact_integer_group_mean(
        folded.codes,
        a,
        folded.present.shape[0],
        fill_value,
        dtype,
    )
    # the exact mean fills its own empty groups with the fill already; the
    # dense groups are all present, so every dense slot is a computed mean
    return cast(
        "npt.NDArray[Any]",
        scatter_groups(cast("npt.NDArray[np.generic]", dense), folded.present, size, fill_value),
    )
