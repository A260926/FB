"""
Maximin and minimax distance designs.

Distance-based designs select points so that they are well spread out
over the design space according to an inter-point distance criterion.

A **maximin distance design** maximizes the minimum pairwise Euclidean
distance between design points, spreading points apart from each other.
This implementation searches over Latin hypercube designs (each column
is a permutation of cell indices) using a coordinate-exchange local
search.

A **minimax distance design** selects points from a candidate set so
that every point in the candidate set (i.e. every point of the design
space) is close to some selected design point, minimizing the maximum
distance from any candidate to its nearest selected point. This is a
k-center / facility-location style criterion, also refined by local
search.

References
----------
Johnson, M. E., Moore, L. M., & Ylvisaker, D. (1990). Minimax and
    maximin distance designs. *Journal of Statistical Planning and
    Inference*, 26(2), 131-148.
"""

from __future__ import annotations

import numpy as np
from scipy.spatial.distance import cdist, pdist


__all__ = ["maximin_design", "minimax_design"]

# Row chunk size for the one-off full scan of the initial pairwise
# distances. The local search itself only ever needs length-n buffers.
_PDIST_CHUNK = 64


def _initial_nearest_neighbors(
    design: np.ndarray,
) -> tuple[np.ndarray, np.ndarray]:
    # Nearest-neighbor distance and neighbor index for every row,
    # computed in row chunks so the temporary distance matrix never
    # grows with n_points ** 2. Each pair (i, k), i < k, updates the
    # nearest-neighbor entry of both rows.
    n_points = design.shape[0]
    nn_dist = np.full(n_points, np.inf, dtype=float)
    nn_idx = np.empty(n_points, dtype=int)
    for start in range(0, n_points - 1, _PDIST_CHUNK):
        stop = min(start + _PDIST_CHUNK, n_points)
        sub = design[start:stop]
        chunk = stop - start

        # Pairs with both rows inside the chunk, in condensed order.
        within = pdist(sub)
        first = 0
        for local_i in range(chunk - 1):
            i = start + local_i
            width = chunk - 1 - local_i
            row = within[first : first + width]
            pos = int(row.argmin())
            if row[pos] < nn_dist[i]:
                nn_dist[i] = row[pos]
                nn_idx[i] = start + local_i + 1 + pos
            # The same pair updates the nearest-neighbor entry of the
            # second row.
            for offset, value in enumerate(row):
                k = start + local_i + 1 + offset
                if value < nn_dist[k]:
                    nn_dist[k] = value
                    nn_idx[k] = i
            first += width

        # Pairs with the first row in this chunk and the second past it.
        if stop < n_points:
            cross = cdist(sub, design[stop:])
            row_min = cross.min(axis=1)
            row_arg = cross.argmin(axis=1)
            for local_i in range(chunk):
                i = start + local_i
                if row_min[local_i] < nn_dist[i]:
                    nn_dist[i] = row_min[local_i]
                    nn_idx[i] = stop + row_arg[local_i]

            col_min = cross.min(axis=0)
            col_arg = cross.argmin(axis=0)
            target_dist = nn_dist[stop:]
            update = col_min < target_dist
            target_dist[update] = col_min[update]
            nn_idx[stop:][update] = start + col_arg[update]

    return nn_dist, nn_idx


def maximin_design(
    n_points: int,
    n_factors: int,
    *,
    iterations: int = 200,
    seed: int | np.random.Generator | None = None,
) -> np.ndarray:
    """
    Generate a maximin distance Latin hypercube design.

    Each factor (column) is a random permutation of the cell indices
    ``0, ..., n_points - 1``, with points placed at cell centers. A
    coordinate-exchange local search swaps pairs of cell indices
    within a randomly chosen column to maximize the minimum pairwise
    Euclidean distance between design points.

    Only the two swapped rows move, so each iteration updates just the
    nearest-neighbor information of those rows and of the rows whose
    nearest neighbor is one of them, in O(n_points) work and O(n_points)
    scratch space instead of a full O(n_points ** 2) distance scan.

    Parameters
    ----------
    n_points : int
        Number of design points, must be at least 2.
    n_factors : int
        Number of factors (dimensions), must be at least 1.
    iterations : int, optional
        Number of local-search iterations, must be at least 0.
        Default is 200.
    seed : int or numpy.random.Generator, optional
        Seed or generator for reproducibility.

    Returns
    -------
    design : ndarray of shape (n_points, n_factors)
        Design points in :math:`[0, 1)^{\\text{n\\_factors}}`, with
        each column a Latin hypercube permutation of cell centers.

    Raises
    ------
    ValueError
        If ``n_points < 2``, ``n_factors < 1``, or ``iterations < 0``.

    Examples
    --------
    >>> design = maximin_design(5, 2, iterations=50, seed=0)
    >>> design.shape
    (5, 2)
    >>> bool(np.all((design >= 0) & (design < 1)))
    True

    Each column is a Latin hypercube permutation of cell centers:

    >>> cells = np.floor(design[:, 0] * 5).astype(int)
    >>> np.sort(cells)
    array([0, 1, 2, 3, 4])
    """
    if n_points < 2:
        raise ValueError(f"n_points must be at least 2, got {n_points}")
    if n_factors < 1:
        raise ValueError(f"n_factors must be at least 1, got {n_factors}")
    if iterations < 0:
        raise ValueError(f"iterations must be at least 0, got {iterations}")

    rng = np.random.default_rng(seed)
    cells = np.empty((n_points, n_factors), dtype=int)
    for j in range(n_factors):
        cells[:, j] = rng.permutation(n_points)

    design = (cells + 0.5) / n_points
    nn_dist, nn_idx = _initial_nearest_neighbors(design)
    best_min_dist = float(nn_dist.min())

    # Reused scratch buffers: a swap only touches two rows, so nothing
    # allocated below grows with n_points ** 2.
    nn_dist_backup = np.empty(n_points, dtype=float)
    nn_idx_backup = np.empty(n_points, dtype=int)
    row_dist = np.empty(n_points, dtype=float)
    swapped = np.zeros(n_points, dtype=bool)

    for _ in range(iterations):
        j = rng.integers(n_factors)
        r1, r2 = rng.choice(n_points, size=2, replace=False)

        # Rows whose nearest neighbor is one of the swapped rows get
        # stale nearest-neighbor data and must be rescanned afterwards.
        dependent = (nn_idx == r1) | (nn_idx == r2)

        np.copyto(nn_dist_backup, nn_dist)
        np.copyto(nn_idx_backup, nn_idx)

        # Swap cell indices and the matching point coordinates. The
        # coordinate swap is exact, so the design stays equal to
        # (cells + 0.5) / n_points at all times.
        cells[r1, j], cells[r2, j] = cells[r2, j], cells[r1, j]
        design[r1, j], design[r2, j] = design[r2, j], design[r1, j]

        dist_to_r1 = cdist(design[r1 : r1 + 1], design).ravel()
        dist_to_r2 = cdist(design[r2 : r2 + 1], design).ravel()
        dist_to_r1[r1] = np.inf
        dist_to_r2[r2] = np.inf

        nn_dist[r1] = dist_to_r1.min()
        nn_idx[r1] = dist_to_r1.argmin()
        nn_dist[r2] = dist_to_r2.min()
        nn_idx[r2] = dist_to_r2.argmin()

        swapped[r1] = True
        swapped[r2] = True

        for i in np.flatnonzero(dependent & ~swapped):
            row_dist[:] = cdist(design[i : i + 1], design).ravel()
            row_dist[i] = np.inf
            nn_dist[i] = row_dist.min()
            nn_idx[i] = row_dist.argmin()

        free_rows = ~dependent & ~swapped
        candidates = dist_to_r1[free_rows]
        better = candidates < nn_dist[free_rows]
        better_idx = np.flatnonzero(free_rows)[better]
        nn_dist[better_idx] = candidates[better]
        nn_idx[better_idx] = r1
        candidates = dist_to_r2[free_rows]
        better = candidates < nn_dist[free_rows]
        better_idx = np.flatnonzero(free_rows)[better]
        nn_dist[better_idx] = candidates[better]
        nn_idx[better_idx] = r2

        candidate_min_dist = float(nn_dist.min())
        if candidate_min_dist > best_min_dist:
            best_min_dist = candidate_min_dist
        else:
            # Revert the swap and restore the nearest-neighbor state.
            cells[r1, j], cells[r2, j] = cells[r2, j], cells[r1, j]
            design[r1, j], design[r2, j] = design[r2, j], design[r1, j]
            np.copyto(nn_dist, nn_dist_backup)
            np.copyto(nn_idx, nn_idx_backup)

        swapped[r1] = False
        swapped[r2] = False

    return design


def minimax_design(
    n_points: int,
    n_factors: int,
    *,
    n_candidates: int = 1000,
    iterations: int = 200,
    seed: int | np.random.Generator | None = None,
) -> np.ndarray:
    """
    Generate a minimax distance design.

    Points are selected from a random candidate set in
    :math:`[0, 1)^{\\text{n\\_factors}}` to minimize the maximum
    distance from any candidate point to its nearest selected design
    point. After a random initialization, a local search swaps a
    selected point with an unselected candidate whenever doing so
    reduces this criterion.

    Parameters
    ----------
    n_points : int
        Number of design points, must be at least 1.
    n_factors : int
        Number of factors (dimensions), must be at least 1.
    n_candidates : int, optional
        Number of candidate points to sample, must be at least
        ``n_points``. Default is 1000.
    iterations : int, optional
        Number of local-search iterations, must be at least 0.
        Default is 200.
    seed : int or numpy.random.Generator, optional
        Seed or generator for reproducibility.

    Returns
    -------
    design : ndarray of shape (n_points, n_factors)
        Design points in :math:`[0, 1)^{\\text{n\\_factors}}`, selected
        from the candidate set.

    Raises
    ------
    ValueError
        If ``n_points < 1``, ``n_factors < 1``,
        ``n_candidates < n_points``, or ``iterations < 0``.

    Examples
    --------
    >>> design = minimax_design(5, 2, n_candidates=200, seed=0)
    >>> design.shape
    (5, 2)
    >>> bool(np.all((design >= 0) & (design < 1)))
    True
    >>> np.unique(design, axis=0).shape[0]
    5
    """
    if n_points < 1:
        raise ValueError(f"n_points must be at least 1, got {n_points}")
    if n_factors < 1:
        raise ValueError(f"n_factors must be at least 1, got {n_factors}")
    if n_candidates < n_points:
        raise ValueError(
            f"n_candidates must be at least n_points, got "
            f"n_candidates={n_candidates}, n_points={n_points}"
        )
    if iterations < 0:
        raise ValueError(f"iterations must be at least 0, got {iterations}")

    rng = np.random.default_rng(seed)
    candidates = rng.random((n_candidates, n_factors))

    selected = rng.choice(n_candidates, size=n_points, replace=False)

    def criterion(selected_idx: np.ndarray) -> float:
        distances = cdist(candidates, candidates[selected_idx])
        return distances.min(axis=1).max()

    best_criterion = criterion(selected)
    all_indices = np.arange(n_candidates)

    for _ in range(iterations):
        unselected = np.setdiff1d(all_indices, selected, assume_unique=True)
        pos = rng.integers(n_points)
        new_idx = rng.choice(unselected)
        old_idx = selected[pos]
        selected[pos] = new_idx
        new_criterion = criterion(selected)
        if new_criterion < best_criterion:
            best_criterion = new_criterion
        else:
            selected[pos] = old_idx

    return candidates[selected]
