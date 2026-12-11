# ----------------------------------------------------------------------------
# Copyright (c) 2013--, scikit-bio development team.
#
# Distributed under the terms of the Modified BSD License.
#
# The full license is in the file LICENSE.txt, distributed with this software.
# ----------------------------------------------------------------------------

import numpy as np

from skbio.util import get_rng


def subsample_counts(counts, n, replace=False, seed=None):
    """Randomly subsample from a vector of counts, with or without replacement.

    Trimmed tree: the upstream version delegates to ``biom.subsample``; this
    copy draws the same distributions with NumPy so that no compiled
    dependency is required.
    """
    if n < 0:
        raise ValueError("n cannot be negative.")
    counts = np.asarray(counts)
    counts = counts.astype(int, casting="unsafe")
    if counts.ndim != 1:
        raise ValueError("Only 1-D vectors are supported.")
    counts_sum = counts.sum()
    if n > counts_sum and not replace:
        raise ValueError(
            "Cannot subsample more items than exist in input "
            "counts vector when `replace=False`."
        )
    rng = get_rng(seed)
    if replace:
        return rng.multinomial(n, counts / counts_sum)
    if n == counts_sum:
        return counts.copy()
    return rng.multivariate_hypergeometric(counts, n)
