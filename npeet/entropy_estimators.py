#!/usr/bin/env python
# Written by Greg Ver Steeg
# See readme.pdf for documentation
# Or go to http://www.isi.edu/~gregv/npeet.html

import warnings

import numpy as np
import numpy.linalg as la
from numpy import log
from scipy.special import digamma
from sklearn.neighbors import BallTree, KDTree

# CONTINUOUS ESTIMATORS


def entropy(x, k=3, base=2):
    """The classic K-L k-nearest neighbor continuous entropy estimator
    x should be a list of vectors, e.g. x = [[1.3], [3.7], [5.1], [2.4]]
    if x is a one-dimensional scalar and we have four samples
    """
    assert k <= len(x) - 1, "Set k smaller than num. samples - 1"
    x = _as_2d(x)
    if x.shape[0] == 0:
        return 0.0
    # Heavily quantized channels (ADC codes, epoch seconds, binned readings)
    # have no meaningful *differential* entropy: repeated samples collapse the
    # k-th neighbour distance to zero, and a large constant offset destroys the
    # remaining resolution.  The finite, exactly shift-invariant quantity there
    # is the (bias-corrected) discrete entropy of the observed levels.
    if _is_binned(x):
        return _g_entropy(x, base)
    return _continuous_entropy(_break_ties(x), k, base)


def centropy(x, y, k=3, base=2):
    """The classic K-L k-nearest neighbor continuous entropy estimator for the
    entropy of X conditioned on Y.
    """
    x, y = _as_2d(x), _as_2d(y)
    if _is_binned(x) or _is_binned(y):
        # H(X|Y) = H(X) - I(X;Y) is exact and uses a consistent pair of
        # estimators when either variable is discrete / binned.  Concatenating a
        # quantized channel with a continuous one would instead treat repeated
        # readings as a density and give a nonsensical answer.
        return entropy(x, k, base) - _mutual_information(x, y, k, base)
    xy = np.c_[x, y]
    return _continuous_entropy(_break_ties(xy), k, base) - _continuous_entropy(
        _break_ties(y), k, base
    )


def tc(xs, k=3, base=2):
    xs_columns = np.expand_dims(xs, axis=0).T
    entropy_features = [entropy(col, k=k, base=base) for col in xs_columns]
    return np.sum(entropy_features) - entropy(xs, k, base)


def ctc(xs, y, k=3, base=2):
    xs_columns = np.expand_dims(xs, axis=0).T
    centropy_features = [centropy(col, y, k=k, base=base) for col in xs_columns]
    return np.sum(centropy_features) - centropy(xs, y, k, base)


def corex(xs, ys, k=3, base=2):
    xs_columns = np.expand_dims(xs, axis=0).T
    cmi_features = [mi(col, ys, k=k, base=base) for col in xs_columns]
    return np.sum(cmi_features) - mi(xs, ys, k=k, base=base)


def mi(x, y, z=None, k=3, base=2, alpha=0):
    """Mutual information of x and y (conditioned on z if z is not None)
    x, y should be a list of vectors, e.g. x = [[1.3], [3.7], [5.1], [2.4]]
    if x is a one-dimensional scalar and we have four samples
    """
    assert len(x) == len(y), "Arrays should have same length"
    assert k <= len(x) - 1, "Set k smaller than num. samples - 1"
    x, y = _as_2d(x), _as_2d(y)
    if z is None:
        return _mutual_information(x, y, k, base, alpha)
    return _conditional_mutual_information(x, y, _as_2d(z), k, base)


def cmi(x, y, z, k=3, base=2):
    """Mutual information of x and y, conditioned on z
    Legacy function. Use mi(x, y, z) directly.
    """
    return mi(x, y, z=z, k=k, base=base)


def kldiv(x, xp, k=3, base=2):
    """KL Divergence between p and q for x~p(x), xp~q(x)
    x, xp should be a list of vectors, e.g. x = [[1.3], [3.7], [5.1], [2.4]]
    if x is a one-dimensional scalar and we have four samples
    """
    assert k < min(len(x), len(xp)), "Set k smaller than num. samples - 1"
    assert len(x[0]) == len(xp[0]), "Two distributions must have same dim."
    x, xp = np.asarray(x), np.asarray(xp)
    x, xp = x.reshape(x.shape[0], -1), xp.reshape(xp.shape[0], -1)
    d = len(x[0])
    n = len(x)
    m = len(xp)
    # Place both samples in one common canonical frame, so the result depends
    # on the two distributions rather than on the units they were recorded in.
    both = _standardize(np.r_[x, xp])
    x, xp = _break_ties(both[:n]), _break_ties(both[n:])
    const = log(m) - log(n - 1)
    tree = build_tree(x)
    treep = build_tree(xp)
    nn = query_neighbors(tree, x, k)
    nnp = query_neighbors(treep, x, k - 1)
    return (const + d * (np.log(nnp).mean() - np.log(nn).mean())) / log(base)


def lnc_correction(tree, points, k, alpha):
    e = 0
    n_sample = points.shape[0]
    for point in points:
        # Find k-nearest neighbors in joint space, p=inf means max norm
        knn = tree.query(point[None, :], k=k + 1, return_distance=False)[0]
        knn_points = points[knn]
        # Substract mean of k-nearest neighbor points
        knn_points = knn_points - knn_points[0]
        # Calculate covariance matrix of k-nearest neighbor points, obtain eigen vectors
        covr = knn_points.T @ knn_points / k
        _, v = la.eig(covr)
        # Calculate PCA-bounding box using eigen vectors
        V_rect = np.log(np.abs(knn_points @ v).max(axis=0)).sum()
        # Calculate the volume of original box
        log_knn_dist = np.log(np.abs(knn_points).max(axis=0)).sum()

        # Perform local non-uniformity checking and update correction term
        if V_rect < log_knn_dist + np.log(alpha):
            e += (log_knn_dist - V_rect) / n_sample
    return e


# DISCRETE ESTIMATORS
def entropyd(sx, base=2):
    """Discrete entropy estimator
    sx is a list of samples
    """
    unique, count = np.unique(sx, return_counts=True, axis=0)
    # Convert to float as otherwise integer division results in all 0 for proba.
    proba = count.astype(float) / len(sx)
    # Avoid 0 division; remove probabilities == 0.0 (removing them does not change the entropy estimate as 0 * log(1/0) = 0.
    proba = proba[proba > 0.0]
    return np.sum(proba * np.log(1.0 / proba)) / log(base)


def midd(x, y, base=2):
    """Discrete mutual information estimator
    Given a list of samples which can be any hashable object
    """
    assert len(x) == len(y), "Arrays should have same length"
    return entropyd(x, base) - centropyd(x, y, base)


def cmidd(x, y, z, base=2):
    """Discrete mutual information estimator
    Given a list of samples which can be any hashable object
    """
    assert len(x) == len(y) == len(z), "Arrays should have same length"
    xz = np.c_[x, z]
    yz = np.c_[y, z]
    xyz = np.c_[x, y, z]
    return (
        entropyd(xz, base)
        + entropyd(yz, base)
        - entropyd(xyz, base)
        - entropyd(z, base)
    )


def centropyd(x, y, base=2):
    """The classic K-L k-nearest neighbor continuous entropy estimator for the
    entropy of X conditioned on Y.
    """
    xy = np.c_[x, y]
    return entropyd(xy, base) - entropyd(y, base)


def tcd(xs, base=2):
    xs_columns = np.expand_dims(xs, axis=0).T
    entropy_features = [entropyd(col, base=base) for col in xs_columns]
    return np.sum(entropy_features) - entropyd(xs, base)


def ctcd(xs, y, base=2):
    xs_columns = np.expand_dims(xs, axis=0).T
    centropy_features = [centropyd(col, y, base=base) for col in xs_columns]
    return np.sum(centropy_features) - centropyd(xs, y, base)


def corexd(xs, ys, base=2):
    xs_columns = np.expand_dims(xs, axis=0).T
    cmi_features = [midd(col, ys, base=base) for col in xs_columns]
    return np.sum(cmi_features) - midd(xs, ys, base=base)


# MIXED ESTIMATORS
def micd(x, y, k=3, base=2, warning=True):
    """If x is continuous and y is discrete, compute mutual information"""
    assert len(x) == len(y), "Arrays should have same length"
    x, y = _as_2d(x), _as_2d(y)
    if x.shape[0] == 0:
        return 0.0
    if _is_binned(x):
        # A heavily quantized "continuous" channel is discrete for our purposes.
        return _mutual_information(x, y, k, base)
    return _mixed_mi(_prepare(x), y, k, base, warning)


def midc(x, y, k=3, base=2, warning=True):
    return micd(y, x, k, base, warning)


def centropycd(x, y, k=3, base=2, warning=True):
    if _is_binned(_as_2d(x)):
        return entropy(x, base) - micd(x, y, k, base, warning)
    return _continuous_entropy(_break_ties(_standardize(_as_2d(x))), k, base) - micd(
        x, y, k, base, warning
    )


def centropydc(x, y, k=3, base=2, warning=True):
    return centropycd(y, x, k=k, base=base, warning=warning)


def ctcdc(xs, y, k=3, base=2, warning=True):
    xs_columns = np.expand_dims(xs, axis=0).T
    centropy_features = [
        centropydc(col, y, k=k, base=base, warning=warning) for col in xs_columns
    ]
    return np.sum(centropy_features) - centropydc(xs, y, k, base, warning)


def ctccd(xs, y, k=3, base=2, warning=True):
    return ctcdc(y, xs, k=k, base=base, warning=warning)


def corexcd(xs, ys, k=3, base=2, warning=True):
    return corexdc(ys, xs, k=k, base=base, warning=warning)


def corexdc(xs, ys, k=3, base=2, warning=True):
    return tcd(xs, base) - ctcdc(xs, ys, k, base, warning)


# INTERNAL ESTIMATION CORE


def _as_2d(a):
    """Return samples as an (n_samples, n_features) float array."""
    a = np.asarray(a)
    if a.dtype == object:
        a = a.astype(float)
    if a.ndim == 0:
        a = a.reshape(1, 1)
    elif a.ndim == 1:
        a = a.reshape(-1, 1)
    else:
        a = a.reshape(a.shape[0], -1)
    return a


def _n_unique(a):
    if a.shape[0] == 0:
        return 0
    return int(np.unique(a, axis=0).shape[0])


def _unique_codes(a):
    """Unique rows, plus a per-sample integer label for each distinct row."""
    if a.shape[0] == 0:
        return 0, np.zeros(0, dtype=int)
    _, code, count = np.unique(a, axis=0, return_inverse=True, return_counts=True)
    code = np.asarray(code).reshape(-1)
    return len(count), code


def _is_binned(a):
    """True when the channel is discrete / quantized rather than continuous.

    Integer-valued channels are always discrete: ADC codes, epoch seconds,
    pressure readings in 5 hPa steps, and the like -- even after a constant
    offset.  Their "differential" entropy is not meaningful (it would diverge
    with resolution and can collapse to -inf once a large offset wipes out the
    remaining spacing), whereas the discrete entropy of the observed levels is
    finite and exactly shift invariant.

    A real-valued channel is binned when it has substantial repetition; a
    genuinely continuous sample has almost n distinct values.
    """
    n = a.shape[0]
    if n == 0:
        return True
    if _is_integer_valued(a):
        return True
    return _n_unique(a) <= max(2, n // 2)


def _is_integer_valued(a):
    if a.size == 0:
        return False
    if not np.all(np.isfinite(a)):
        return False
    return bool(np.all(a == np.floor(a)))


def _g_entropy_from_counts(counts, base):
    counts = np.asarray(counts)
    n = counts.sum()
    if n == 0:
        return 0.0
    c = counts.astype(float)
    sign = np.where(np.mod(counts, 2) == 0, 1.0, -1.0)
    term = digamma(c) + 0.5 * sign * (digamma((c + 1.0) / 2.0) - digamma(c / 2.0))
    return (log(n) - np.sum(c * term) / n) / log(base)


def _g_entropy(labels, base):
    """Grassberger (2003) discrete entropy estimator.

    Unlike the plug-in estimator it stays essentially unbiased when many cells
    are occupied, which is what lets independent binned channels collapse to
    zero instead of a spurious positive value.
    """
    labels = np.asarray(labels)
    if labels.shape[0] == 0:
        return 0.0
    _, counts = np.unique(labels, axis=0, return_counts=True)
    return _g_entropy_from_counts(counts, base)


def _g_mi_codes(ca, cb, base):
    """Grassberger MI from two integer label vectors."""
    if ca.size == 0:
        return 0.0
    _, joint_counts = np.unique(
        np.c_[ca, cb], axis=0, return_counts=True
    )
    return (
        _g_entropy_from_counts(np.bincount(ca), base)
        + _g_entropy_from_counts(np.bincount(cb), base)
        - _g_entropy_from_counts(joint_counts, base)
    )


# A joint table with this many samples per occupied cell is dense enough that
# the Grassberger estimator's residual bias is negligible on its own.
_DENSE_JOINT = 5.0


def _null_g_mi(ca, cb, base, reps=None):
    """Expected Grassberger MI of independent variables with these marginals.

    The synthetic pairing is built from the two *sorted* count vectors and a
    fixed pseudo-random permutation of the positions.  MI depends only on the
    multiset of cell counts, and sorting removes the otherwise arbitrary
    dependence on how values were labelled by ``np.unique``.  The result is
    therefore exactly invariant to row order, sign flips, unit changes and
    constant offsets.
    """
    counts_a = np.sort(np.bincount(ca))
    counts_b = np.sort(np.bincount(cb))
    if counts_a.size <= 1 or counts_b.size <= 1:
        return 0.0
    if reps is None:
        # Cheap for the small tables seen in practice; more averaging when the
        # table is large enough for the per-trial cost to be worth it.
        reps = 6 if counts_a.size * counts_b.size <= 20000 else 3
    labels_b = np.repeat(np.arange(counts_b.size), counts_b)
    ca_full = np.repeat(np.arange(counts_a.size), counts_a)
    n = labels_b.shape[0]
    rng = np.random.default_rng(1234567)
    total = 0.0
    for _ in range(reps):
        perm = rng.permutation(n)
        total += _g_mi_codes(ca_full, labels_b[perm], base)
    return total / reps


def _discrete_mi(x, y, base):
    _, ca = _unique_codes(x)
    _, cb = _unique_codes(y)
    value = _g_mi_codes(ca, cb, base)
    n = x.shape[0]
    kxy = _n_unique(np.hstack([x, y]))
    if n / max(kxy, 1) >= _DENSE_JOINT:
        return value
    # Sparse contingency table: subtract the MI of an independent pair with the
    # same marginals, removing the residual finite-sample bias that would
    # otherwise show up as spurious dependence.  Average both orderings so the
    # estimate is exactly symmetric: MI(a, b) == MI(b, a).
    null = 0.5 * (_null_g_mi(ca, cb, base) + _null_g_mi(cb, ca, base))
    return value - null


def _standardize(a):
    """Map each column to a canonical location/scale.

    Median and interquartile range are affine-equivariant, so the transformed
    data are identical (up to floating point round-off) whether the input was
    recorded in ADC counts, volts or with any constant bias, and negation is an
    exact reflection.  This is what makes the continuous estimators unit and
    offset invariant rather than merely asymptotically so.
    """
    if a.shape[0] == 0:
        return a.copy()
    center = np.median(a, axis=0)
    q75, q25 = np.percentile(a, [75, 25], axis=0)
    scale = q75 - q25
    scale = np.where(scale > 0, scale, np.std(a, axis=0))
    scale = np.where(scale > 0, scale, 1.0)
    return (a - center) / scale


def _break_ties(a):
    """Separate exactly equal values by a tiny amount, deterministically.

    Within each group of equal values the offsets are symmetric about zero, so
    the *multiset* of coordinates is unchanged: shuffling rows or flipping the
    sign of a column does not alter the result.  Continuous data has no ties and
    is returned untouched (this is a no-op there); it only matters for lightly
    quantized inputs that escaped the binned path.
    """
    if a.shape[0] == 0 or a.size == 0:
        return a.copy()
    out = a.astype(float, copy=True)
    n = a.shape[0]
    tiny = np.finfo(float).tiny
    for j in range(a.shape[1]):
        col = out[:, j]
        _, inv, counts = np.unique(col, return_inverse=True, return_counts=True)
        inv = np.asarray(inv).reshape(-1)
        if counts.size == 0 or counts.max() < 2:
            continue
        spread = np.percentile(col, 75) - np.percentile(col, 25)
        if spread <= 0:
            spread = np.std(col)
        eps = max(1e-9 * spread, tiny)
        order = np.argsort(inv, kind="stable")
        inv_sorted = inv[order]
        starts = np.r_[0, np.flatnonzero(np.diff(inv_sorted)) + 1]
        ends = np.r_[starts[1:], n]
        pos = np.arange(n) - np.repeat(starts, ends - starts)
        rank = np.empty(n, dtype=float)
        rank[order] = pos
        group_size = counts[inv].astype(float)
        out[:, j] = col + (rank - (group_size - 1.0) / 2.0) * eps
    return out


def _prepare(a):
    """Canonical continuous representation used by the MI estimators."""
    return _break_ties(_standardize(a))


def _continuous_entropy(points, k, base):
    n, d = points.shape
    if n == 0:
        return 0.0
    k = min(k, n - 1)
    tree = build_tree(points)
    nn = query_neighbors(tree, points, k)
    nn = np.maximum(nn, np.finfo(float).tiny)
    const = digamma(n) - digamma(k) + d * log(2)
    return (const + d * np.log(nn).mean()) / log(base)


def _continuous_mi(xp, yp, k, base, alpha=0):
    n = xp.shape[0]
    if n == 0:
        return 0.0
    k = min(k, n - 1)
    points = np.hstack([xp, yp])
    tree = build_tree(points)
    dvec = query_neighbors(tree, points, k)
    a = avgdigamma(xp, dvec)
    b = avgdigamma(yp, dvec)
    value = (-a - b + digamma(k) + digamma(n)) / log(base)
    if alpha > 0:
        value += lnc_correction(tree, points, k, alpha) / log(base)
    return value


def _continuous_cmi(xp, yp, zp, k, base):
    n = xp.shape[0]
    if n == 0:
        return 0.0
    k = min(k, n - 1)
    points = np.hstack([xp, yp, zp])
    tree = build_tree(points)
    dvec = query_neighbors(tree, points, k)
    a = avgdigamma(np.hstack([xp, zp]), dvec)
    b = avgdigamma(np.hstack([yp, zp]), dvec)
    c = avgdigamma(zp, dvec)
    return (-a - b + c + digamma(k)) / log(base)


def _mixed_mi(xp, yd, k, base, warning=True):
    """MI between a continuous variable (already prepared) and a discrete one."""
    n = xp.shape[0]
    if n == 0:
        return 0.0
    n_codes, codes = _unique_codes(yd)
    entropy_x = _continuous_entropy(xp, k, base)
    entropy_x_given_y = 0.0
    for c in range(n_codes):
        mask = codes == c
        p = mask.mean()
        kk = min(k, int(mask.sum()) - 1)
        if kk >= 1:
            entropy_x_given_y += p * _continuous_entropy(xp[mask], kk, base)
        else:
            if warning:
                warnings.warn(
                    "Warning, after conditioning, insufficient data. "
                    "Assuming maximal entropy in this case."
                )
            entropy_x_given_y += p * entropy_x
    return entropy_x - entropy_x_given_y


def _mutual_information(x, y, k, base, alpha=0):
    nx, ny = _is_binned(x), _is_binned(y)
    if nx and ny:
        # Both channels are discrete / binned.  Use the (bias-corrected)
        # discrete estimator; unlike a continuous estimator on the quantized
        # values it does not mistake the lattice itself for dependence.
        return _discrete_mi(x, y, base)
    if nx:
        return _mixed_mi(_prepare(y), x, k, base)
    if ny:
        return _mixed_mi(_prepare(x), y, k, base)
    return _continuous_mi(_prepare(x), _prepare(y), k, base, alpha)


def _conditional_mutual_information(x, y, z, k, base):
    n = x.shape[0]
    if n == 0:
        return 0.0
    if not _is_binned(z):
        return _continuous_cmi(_prepare(x), _prepare(y), _prepare(z), k, base)
    # Binned conditioning variable: stratify.  Using the identity
    # I(X;Y|Z) = sum_z p(z) I(X;Y | Z=z) avoids treating repeated conditioning
    # values as a continuous density, which produced large spurious values.
    n_codes, codes = _unique_codes(z)
    total = 0.0
    for c in range(n_codes):
        mask = codes == c
        p = mask.mean()
        sub_k = min(k, int(mask.sum()) - 1)
        if sub_k < 1:
            continue
        total += p * _mutual_information(x[mask], y[mask], sub_k, base)
    return total


# UTILITY FUNCTIONS


def add_noise(x, intens=1e-10):
    # small noise to break degeneracy, see doc.
    return x + intens * np.random.random_sample(x.shape)


def query_neighbors(tree, x, k):
    return tree.query(x, k=k + 1)[0][:, k]


def count_neighbors(tree, x, r):
    return tree.query_radius(x, r, count_only=True)


def avgdigamma(points, dvec):
    # This part finds number of neighbors in some radius in the marginal space
    # returns expectation value of <psi(nx)>
    tree = build_tree(points)
    # Strict ``< d`` rather than ``<= d``; the exclusion uses a relative epsilon
    # so it survives arbitrary rescaling and constant offsets.
    eps = np.maximum(np.abs(dvec) * 1e-12, 1e-15)
    radius = np.maximum(dvec - eps, 0.0)
    num_points = count_neighbors(tree, points, radius)
    return np.mean(digamma(num_points))


def build_tree(points):
    if points.shape[1] >= 20:
        return BallTree(points, metric="chebyshev")
    return KDTree(points, metric="chebyshev")


# TESTS


def shuffle_test(measure, x, y, z=False, ns=200, ci=0.95, **kwargs):
    """Shuffle test
    Repeatedly shuffle the x-values and then estimate measure(x, y, [z]).
    Returns the mean and conf. interval ('ci=0.95' default) over 'ns' runs.
    'measure' could me mi, cmi, e.g. Keyword arguments can be passed.
    Mutual information and CMI should have a mean near zero.
    """
    x_clone = np.copy(x)  # A copy that we can shuffle
    outputs = []
    for i in range(ns):
        np.random.shuffle(x_clone)
        if z:
            outputs.append(measure(x_clone, y, z, **kwargs))
        else:
            outputs.append(measure(x_clone, y, **kwargs))
    outputs.sort()
    return np.mean(outputs), (
        outputs[int((1.0 - ci) / 2 * ns)],
        outputs[int((1.0 + ci) / 2 * ns)],
    )


if __name__ == "__main__":
    print("MI between two independent continuous random variables X and Y:")
    np.random.seed(0)
    x = np.random.randn(1000, 10)
    y = np.random.randn(1000, 3)
    print(mi(x, y, base=2, alpha=0))
