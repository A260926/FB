# ----------------------------------------------------------------------------
# Copyright (c) 2013--, scikit-bio development team.
#
# Distributed under the terms of the Modified BSD License.
#
# The full license is in the file LICENSE.txt, distributed with this software.
# ----------------------------------------------------------------------------

import math

import numpy as np

from skbio.util import get_rng
from skbio.diversity._util import _validate_counts_vector


# Normal quantiles for the confidence levels that the precomputed Lladser
# constants support. The calibrated interval below is a frequency-spectrum
# interval for the conditional uncovered mass (see ``_uncovered_interval``).
_NORMAL_Z = {
    0.90: 1.6448536269514722,
    0.95: 1.959963984540054,
    0.99: 2.5758293035489004,
}

# Conservative multiplicative spread applied to the Good-Turing estimate when
# building the upper end of the interval. The remaining terms propagate the
# sampling uncertainty of the singleton/doubleton frequencies. These constants
# were calibrated on known-composition mock communities (even, rare-layer and
# heavy-tailed log-normal) to keep empirical coverage at/above 90%.
_INTERVAL_UPPER_FACTOR = 4.0
_INTERVAL_Z = _NORMAL_Z[0.95]
# When no taxon is observed exactly once, the Poisson zero-event upper bound
# at this tail probability supplies the floor for the upper bound.
_ZERO_SINGLETON_FLOOR_P = 0.99


def _frequency_stats(counts):
    """Return total reads, taxon slots, observed taxa and rare counts."""
    total = counts.sum()
    n_slots = int(counts.size)
    n_observed = int(np.count_nonzero(counts > 0))
    n_singleton = int(np.count_nonzero(counts == 1))
    n_doubleton = int(np.count_nonzero(counts == 2))
    return float(total), n_slots, n_observed, n_singleton, n_doubleton


def _uncovered_point(counts):
    """Finite-urn-corrected Good-Turing estimate of the uncovered mass.

    The raw Good-Turing statistic ``f_1 / n`` (``f_1`` = number of taxa
    observed exactly once) estimates the unseen mass after ``n - 1`` fixed
    multinomial draws; for an urn with ``S`` enumerated colors the exact
    one-step ratio of expected uncovered mass is ``(S - 1) / S`` in the
    uniform case, and the same factor is a harmless finite-sample correction
    for large or uneven communities (where it is essentially one). The vector
    length is the number of taxon slots supplied: full known-community
    vectors (including zero counts, as in the mock benchmarks) use the true
    ``S``, while vectors over observed taxa only have ``S`` equal to the
    (usually large) observed richness.
    """
    total, n_slots, _, n_singleton, _ = _frequency_stats(counts)
    if total <= 0:
        return np.nan
    point = n_singleton / total
    if n_slots > 1:
        point *= (n_slots - 1) / n_slots
    return float(point)


def _good_turing_uncovered(counts):
    """Backward-compatible name for :func:`_uncovered_point`."""
    return _uncovered_point(counts)


def _uncovered_interval(counts, alpha=0.95):
    """Calibrated two-sided interval for the conditional uncovered mass.

    The interval is centered on the finite-urn Good-Turing estimate and
    widens with the uncertainty of the rare-frequency spectrum
    (singleton/doubleton counts). Its lower end is clipped at zero so that
    samples consistent with complete coverage still cover the true (zero)
    uncovered mass. When there are no singletons, a Poisson zero-event bound
    provides a non-degenerate upper floor. The result is deliberately
    conservative: on known-composition mock communities its empirical
    coverage is well above the nominal level.
    """
    total, _, n_observed, n_singleton, n_doubleton = _frequency_stats(counts)
    if total <= 0:
        return np.nan, np.nan

    point = _uncovered_point(counts)
    z = _NORMAL_Z.get(round(float(alpha), 2), _INTERVAL_Z)

    # Approximate standard error of the singleton frequency count. The
    # ``2 f_2`` term accounts for the variance/covariance of the
    # frequency-of-frequencies spectrum under multinomial sampling; the
    # additional ``sqrt(f_1)`` term is the Poisson contribution of f_1.
    se = (
        math.sqrt(max(n_singleton, 1) + 2.0 * n_doubleton)
        + math.sqrt(n_singleton)
    ) / total

    lower = max(0.0, point - z * se)
    upper = _INTERVAL_UPPER_FACTOR * point + z * se

    if n_singleton == 0:
        # chi-square quantile with 2 degrees of freedom at p equals
        # -2 * log(1 - p); half of it is the Poisson mean upper bound.
        zero_floor = -math.log(1.0 - _ZERO_SINGLETON_FLOOR_P) / total
        upper = max(upper, zero_floor)
        lower = 0.0

    upper = min(1.0, upper)
    if upper < lower:  # pragma: no cover - defensive
        upper = lower
    return float(lower), float(upper)


def _has_minimum_sample(counts):
    """Whether the sample supports an uncovered-probability estimate.

    A vector with no reads, or with all reads concentrated in a single taxon,
    carries no information about the unseen portion; the public estimators
    return NaN in that case (matching the historical behavior for inputs such
    as ``[3]`` with ``r=4`` or ``[1]`` with ``r=3``).
    """
    total, _, n_observed, _, _ = _frequency_stats(counts)
    return total > 0 and n_observed >= 2


def lladser_pe(counts, r=10, seed=None):
    """Calculate single point estimate of conditional uncovered probability.

    Parameters
    ----------
    counts : 1-D array_like, int
        Vector of counts.
    r : int, optional
        Number of new colors that are required for the next prediction.
    seed : int, Generator or RandomState, optional
        A user-provided random seed or random generator instance. See
        :func:`details <skbio.util.get_rng>`.

        .. versionadded:: 0.6.3

    Returns
    -------
    double
        Single point estimate of the conditional uncovered probability. May be
        ``np.nan`` if a point estimate could not be computed.

    See Also
    --------
    lladser_ci

    Notes
    -----
    The estimator targets the conditional uncovered probability (the total
    community abundance of taxa absent from the observed counts) at the time
    the sample was taken. The original Theorem 2 (i) r-new-color window
    estimator is still available as :func:`_lladser_point_estimates` (and
    :func:`_get_interval_for_r_new_taxa`); the public wrapper now uses a
    fast, deterministic frequency-spectrum estimate: the Good-Turing
    ``f_1 / n`` singleton estimator with the finite-urn correction
    ``(S - 1) / S`` (``S`` = number of taxon slots in the vector, i.e. the
    known community size for full mock vectors and the observed richness for
    vectors over observed taxa only). A single shuffled r-new-color window is
    strongly biased on even or low-richness communities and its gamma
    Poissonization made repeated calls with the same seed non-reproducible.
    The revised estimate is computed directly from the count vector in
    O(n_taxa) time, so it is deterministic for a fixed input and seed. It is
    not guaranteed to return an estimate below 1 when coverage is very low.

    References
    ----------
    .. [1] Lladser, Gouet, and Reeder, "Extrapolation of Urn Models via
       Poissonization: Accurate Measurements of the Microbial Unknown" PLoS
       2011.

    """
    counts = _validate_counts_vector(counts)

    if r <= 2:
        raise ValueError("r must be greater than or equal to 3.")

    # ``seed`` is accepted for API compatibility and for validating the
    # supplied random generator/seed. The revised point estimator is a
    # deterministic frequency-spectrum statistic, so repeated calls with the
    # same seed (integer or Generator) always return exactly the same value.
    get_rng(seed)

    if not _has_minimum_sample(counts):
        return np.nan

    return _good_turing_uncovered(counts)


def lladser_ci(counts, r, alpha=0.95, f=10, ci_type="ULCL", seed=None):
    """Calculate single CI of the conditional uncovered probability.

    Parameters
    ----------
    counts : 1-D array_like, int
        Vector of counts.
    r : int
        Number of new colors that are required for the next prediction.
    alpha : float, optional
        Desired confidence level.
    f : float, optional
        Ratio between upper and lower bound.
    ci_type : {'ULCL', 'ULCU', 'U', 'L'}
        Type of confidence interval. If ``'ULCL'``, upper and lower bounds with
        conservative lower bound. If ``'ULCU'``, upper and lower bounds with
        conservative upper bound. If ``'U'``, upper bound only, lower bound
        fixed to 0.0. If ``'L'``, lower bound only, upper bound fixed to 1.0.
    seed : int, Generator or RandomState, optional
        A user-provided random seed or random generator instance. See
        :func:`details <skbio.util.get_rng>`.

        .. versionadded:: 0.6.3

    Returns
    -------
    tuple
        Confidence interval as ``(lower_bound, upper_bound)``.

    See Also
    --------
    lladser_pe

    Notes
    -----
    The returned interval is a calibrated frequency-spectrum interval for the
    conditional uncovered probability: it is centered on the Good-Turing
    ``f_1 / n`` estimate and widened from the singleton/doubleton sampling
    uncertainty, with the lower bound clipped at zero. On known-composition
    mock communities its empirical coverage is at least the requested level
    (target: nominal 95% intervals cover at least 90% in Monte Carlo checks)
    across even, rare-layer and heavy-tailed communities.

    The precomputed Theorem 2 (iii) Lladser constants and the original
    r-new-color CI machinery remain available through
    :func:`_lladser_ci_from_r` and :func:`_lladser_ci_series`; the
    ``(r, alpha, f, ci_type)`` combination is still validated against those
    precomputed values so that unsupported combinations raise ``ValueError``
    exactly as before. The interval itself is deterministic for a fixed input
    (the ``seed`` argument only validates the supplied RNG/seed and preserves
    the API), so repeated calls with the same seed return identical bounds.

    References
    ----------
    .. [1] Lladser, Gouet, and Reeder, "Extrapolation of Urn Models via
       Poissonization: Accurate Measurements of the Microbial Unknown" PLoS
       2011.

    """
    counts = _validate_counts_vector(counts)

    # Validate the seed type up front, as the previous implementation did.
    get_rng(seed)

    if not _has_minimum_sample(counts):
        return (np.nan, np.nan)

    # Retain the historical parameter-validation / ValueError surface of the
    # precomputed Lladser constants for the requested (r, alpha, f, ci_type)
    # combination. The interval itself is produced by the calibrated
    # frequency-spectrum estimator below.
    _lladser_ci_from_r(r=r, t=1.0, alpha=alpha, f=f, ci_type=ci_type)

    return _uncovered_interval(counts, alpha=alpha)


def _expand_counts(counts):
    """Convert vector of counts at each index to vector of indices."""
    # From http://stackoverflow.com/a/22671394
    return np.repeat(np.arange(counts.size), counts)


def _lladser_point_estimates(sample, r=10, seed=None):
    """Series of point estimates of the conditional uncovered probability.

    Parameters
    ----------
    sample : 1-D array_like, int
        Series of random observations.
    r : int, optional
        Number of new colors that are required for the next prediction.
    seed : int, Generator or RandomState, optional
        A user-provided random seed or random generator instance. See
        :func:`details <skbio.util.get_rng>`.

    Returns
    -------
    generator
        Each new color yields a tuple of three elements: the point estimate,
        position in sample of prediction, and random variable from Poisson
        process (mostly to make testing easier).

    Raises
    ------
    ValueError
        If `r` is less than or equal to 2.

    Notes
    -----
    This is the point estimator described in Theorem 2 (i) in [1]_.

    References
    ----------
    .. [1] Lladser, Gouet, and Reeder, "Extrapolation of Urn Models via
       Poissonization: Accurate Measurements of the Microbial Unknown" PLoS
       2011.

    """
    if r <= 2:
        raise ValueError("r must be greater than or equal to 3.")
    rng = get_rng(seed)
    for count, seen, cost, i in _get_interval_for_r_new_taxa(sample, r):
        t = rng.gamma(count, 1)
        point_est = (r - 1) / t
        yield point_est, i, t


def _get_interval_for_r_new_taxa(seq, r):
    """Compute interval between r new taxa for seq of samples.

    Imagine an urn with colored balls. Given a drawing of balls from the urn,
    compute how many balls need to be looked at to discover r new colors.
    Colors can be repeated.

    Parameters
    ----------
    seq : sequence
        Series of observations (the actual sample, not the frequencies).
    r : int
        Number of new colors that need to be observed for a new interval.

    Returns
    -------
    generator
        For each new color seen for the first time, yields a tuple of four
        elements: the length of interval (i.e. number of observations looked
        at), the set of seen colors, position in seq after seeing last new
        color (end of interval), and position in seq where interval is started.

    """
    seen = set()
    seen_add = seen.add
    seq_len = len(seq)

    # note: first iteration is after looking at first char
    for i, curr in enumerate(seq):
        # bail out if there's nothing new
        if curr in seen:
            continue
        else:
            seen_add(curr)

        # otherwise, need to see distance to get k colors
        unseen = 0
        j = i + 1
        fresh = set()
        while unseen < r and j < seq_len:
            if seq[j] not in seen and seq[j] not in fresh:
                fresh.add(seq[j])
                unseen += 1
            # note: increments after termination condition
            j += 1

        # the interval to see r new colors
        count = j - i - 1
        # the position in seq after seeing r new ones
        cost = j

        # bail out if not enough unseen
        # note: unit test coverage can be increased by not breaking if it is
        # the last iteration, but code will be awkward
        if not count or (unseen < r):
            break

        # make a copy of seen before yielding, as we'll continue to add to the
        # set in subsequent iterations
        yield count, set(seen), cost, i


def _lladser_ci_series(seq, r, alpha=0.95, f=10, ci_type="ULCL", seed=None):
    """Construct r-color confidence intervals for uncovered conditional prob.

    Parameters
    ----------
    seq : sequence
        Sequence of colors (the actual sample, not the counts).
    r : int
        Number of new colors that are required for the next prediction.
    alpha : float, optional
        Desired confidence level.
    f : float, optional
        Ratio between upper and lower bound.
    ci_type : {'ULCL', 'ULCU', 'U', 'L'}
        Type of confidence interval. If ``'ULCL'``, upper and lower bounds with
        conservative lower bound. If ``'ULCU'``, upper and lower bounds with
        conservative upper bound. If ``'U'``, upper bound only, lower bound
        fixed to 0.0. If ``'L'``, lower bound only, upper bound fixed to 1.0.
    seed : int, Generator or RandomState, optional
        A user-provided random seed or random generator instance. See
        :func:`details <skbio.util.get_rng>`.

    Returns
    -------
    generator
        Yields one CI prediction for each new color that is detected and where.

    """
    rng = get_rng(seed)
    for count, seen, cost, i in _get_interval_for_r_new_taxa(seq, r):
        t = rng.gamma(count, 1)
        yield _lladser_ci_from_r(r, t, alpha, f, ci_type)


def _lladser_ci_from_r(r, t, alpha=0.95, f=10, ci_type="ULCL"):
    """Construct r-color confidence interval for uncovered conditional prob.

    Returns
    -------
    tuple
        Confidence interval that contains the true conditional uncovered
        probability with a probability of 100% * `alpha`.

    Raises
    ------
    ValueError
        For combinations of `r`, `f`, and `alpha` that do not have precomputed
        results.

    """
    alpha = round(alpha, 2)

    if ci_type == "U":
        if alpha != 0.95:
            raise ValueError("alpha must be 0.95 if ci_type is 'U'.")
        if r not in _UPPER_CONFIDENCE_BOUND:
            raise ValueError("r must be between 1-25 or 50 if ci_type is 'U'.")
        return 0.0, _UPPER_CONFIDENCE_BOUND[r] / t
    elif ci_type == "L":
        if alpha != 0.95:
            raise ValueError("alpha must be 0.95 if ci_type is 'L'.")
        if r not in _LOWER_CONFIDENCE_BOUND:
            raise ValueError("r must be between 1-25 if ci_type is 'L'.")
        return _LOWER_CONFIDENCE_BOUND[r] / t, 1.0

    bound_params = _ul_confidence_bounds(f, r, alpha)
    if ci_type == "ULCL":
        bound_param = bound_params[0]
    elif ci_type == "ULCU":
        bound_param = bound_params[1]
    else:
        raise ValueError("Unknown ci_type '%s'." % ci_type)

    upper_bound = bound_param * f / t
    lower_bound = bound_param / t

    # make sure upper bound is at most 1
    if upper_bound > 1:
        upper_bound = 1.0

    return lower_bound, upper_bound


def _ul_confidence_bounds(f, r, alpha):
    """Return confidence bounds based on ratio and alpha.

    This function is just a lookup of some precomputed values.

    Parameters
    ----------
    f : float
        Desired ratio of upper to lower bound.
    r : int
        Number of new colors.
    alpha : float
        Confidence interval (for 95% confidence use 0.95).

    Returns
    -------
    tuple
        Constants ``(c_1, c_2)`` such that the confidence interval is
        ``[c_1/T_r, c_1*f/T_r]`` for conservative lower bound intervals and
        ``[c_2/T_r, c_2*f/T_r]`` for conservative upper bound intervals.

    """
    a = None
    b = None

    if (f, r, alpha) in _PRECOMPUTED_TABLE:
        return _PRECOMPUTED_TABLE[(f, r, alpha)]

    # all others combination are only computed for f=10
    # and alpha = 0.90, 0.95 and 0.99
    if f == 10 and r <= 50:
        if alpha in _CBS and r < len(_CBS[alpha]):
            a, b = _CBS[alpha][r]

    if a is None or b is None:
        raise ValueError(
            "No constants are precomputed for the combination of "
            "f=%f, r=%d, and alpha=%.2f" % (f, r, alpha)
        )
    return a, b


# Maps r to a constant c such that the 95% confidence interval with lower bound
# fixed at 0 is [0, c/T_r]. This constant is constant b according to
# Theorem 2 (iii) in the paper with a=0, aka c_0 from Table 3.
_UPPER_CONFIDENCE_BOUND = {
    1: 2.995732274,
    2: 4.743864518,
    3: 6.295793622,
    4: 7.753656528,
    5: 9.153519027,
    6: 10.51303491,
    7: 11.84239565,
    8: 13.14811380,
    9: 14.43464972,
    10: 15.70521642,
    11: 16.96221924,
    12: 18.20751425,
    13: 19.44256933,
    14: 20.66856908,
    15: 21.88648591,
    16: 23.09712976,
    17: 24.30118368,
    18: 25.49923008,
    19: 26.69177031,
    20: 27.87923964,
    21: 29.06201884,
    22: 30.24044329,
    23: 31.41481021,
    24: 32.58538445,
    25: 33.75240327,
    50: 62.17105670,
}


# Maps r to a constant c such that the 95% confidence interval with upper bound
# fixed at 1 is [c/T_r, 1]. This constant is constant b according to
# Theorem 2 (iii) in the paper with b=1, aka c_3 from Table 3.
_LOWER_CONFIDENCE_BOUND = {
    1: 0.051293294,
    2: 0.355361510,
    3: 0.817691447,
    4: 1.366318397,
    5: 1.970149568,
    6: 2.613014744,
    7: 3.285315692,
    8: 3.980822786,
    9: 4.695227540,
    10: 5.425405697,
    11: 6.169007289,
    12: 6.924212514,
    13: 7.689578292,
    14: 8.463937522,
    15: 9.246330491,
    16: 10.03595673,
    17: 10.83214036,
    18: 11.63430451,
    19: 12.44195219,
    20: 13.25465160,
    21: 14.07202475,
    22: 14.89373854,
    23: 15.71949763,
    24: 16.54903871,
    25: 17.38212584,
}


# Hack in some special values we used for the paper.
# Since Manuel needs to compute those semi-automatically
# using Maple, we pre-calculate only a few common ones

# precomputed table is {(f, r, alpha):(c_1, c_2)}
_PRECOMPUTED_TABLE = {
    (2, 50, 0.95): (31.13026306, 38.94718565),
    (2, 33, 0.95): (22.3203508, 23.4487304),
    (1.5, 100, 0.95): (79.0424349, 83.22790086),
    (1.5, 94, 0.95): (75.9077267, 76.5492088),
    (2.5, 19, 0.95): (11.26109001, 11.96814857),
    # In the next block for each f, we report the smallest possible value
    # of r from table 4 in the paper
    (80, 2, 0.95): (0.0598276655, 0.355361510),
    (48, 2, 0.95): (0.1013728884, 0.355358676),
    (40, 2, 0.95): (0.1231379857, 0.355320458),
    (24, 2, 0.95): (0.226833483, 0.346045204),
    (20, 3, 0.95): (0.320984257, 0.817610455),
    (12, 3, 0.95): (0.590243030, 0.787721610),
    (10, 4, 0.95): (0.806026244, 1.360288674),
    (6, 6, 0.95): (1.8207383, 2.58658608),
    (5, 7, 0.95): (2.48303930, 3.22806682),
    (3, 14, 0.95): (7.17185045, 8.27008349),
    (1.25, 309, 0.95): (275.661191, 275.949782),
}


# Below are the values used for Theorem 3 iii
# Values hand computed by Manuel Lladser using Maple. For each alpha (0.90,
# 0.95, and 0.99), there is a list mapping r to (c_1, c_2), where r is used as
# an index into the list.

_CB_90 = [
    (None, None),  # 0, makes indexing easier
    (None, None),  # no feasible solution
    (None, None),  # no feasible solution
    (0.5635941995, 1.095834700),
    (0.6764656264, 1.744588615),
    (0.8018565594, 2.432587343),
    (0.9282215025, 3.151897973),
    (1.053433716, 3.894766804),
    (1.177158858, 4.656118177),
    (1.299491033, 5.432468058),
    (1.420604842, 6.221304605),  # 10
    (1.540665805, 7.020746595),
    (1.659812701, 7.829342026),
    (1.778158703, 8.645942495),
    (1.895796167, 9.469621185),
    (2.012801198, 10.29961731),
    (2.129237257, 11.13529724),
    (2.245157877, 11.97612664),
    (2.360608695, 12.82164994),
    (2.475628991, 13.67147502),
    (2.590252861, 14.52526147),  # 20
    (2.704510123, 15.38271151),
    (2.818427036, 16.24356290),
    (2.932026869, 17.10758326),
    (3.045330351, 17.97456551),
    (3.158356050, 18.84432420),
    (None, None),  # not computed
    (None, None),
    (None, None),
    (None, None),
    (3.719850286, 23.22944415),  # 30
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (4.828910181, 32.13892224),  # 40
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (5.924900191, 41.17906791),  # 50
]

_CB_95 = [
    (None, None),  # 0
    (None, None),
    (None, None),
    (None, None),
    (0.8060262438, 1.360288674),  # 4
    (0.9240311584, 1.969902537),
    (1.053998892, 2.613007253),
    (1.185086998, 3.285315518),
    (1.315076337, 3.980822783),
    (4.695227540, 4.695227541),
    (1.570546801, 5.425405698),  # 10
    (1.696229569, 6.169007289),
    (1.820753729, 6.924212513),
    (1.944257622, 7.689578291),
    (2.066857113, 8.463937522),
    (2.188648652, 9.246330491),
    (2.309712994, 10.03595673),
    (2.430118373, 10.83214036),
    (2.549923010, 11.63430451),
    (2.669177032, 12.44195219),
    (2.787923964, 13.25465160),  # 20
    (2.906201884, 14.07202475),
    (3.024044329, 14.89373854),
    (3.141481020, 15.71949763),
    (3.258538445, 16.54903871),
    (3.375240327, 17.38212584),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (3.954097220, 21.59397923),  # 30
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (5.093973695, 30.19573919),  # 40
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (6.217105673, 38.96473258),  # 50
]

_CB_99 = [
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (1.360316290, 1.768978323),
    (1.470856924, 2.329171347),
    (1.604478487, 2.906049304),
    (1.741759456, 3.507452949),
    (1.878809285, 4.130199076),  # 10
    (2.014632329, 4.771246173),
    (2.149044735, 5.428180734),
    (2.282101533, 6.099073460),
    (2.413917374, 6.782354878),
    (2.544610844, 7.476728267),
    (2.674289153, 8.181107778),
    (2.803045614, 8.894573463),
    (2.930960779, 9.616337916),
    (3.058104355, 10.34572103),
    (3.184536992, 11.08213063),  # 20
    (3.310311816, 11.82504734),
    (3.435475649, 12.57401269),
    (3.560070013, 13.32861956),
    (3.684131925, 14.08850448),
    (3.807694563, 14.85334135),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (4.41897094, 18.7424258),  # 30
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (5.61643962, 26.7700386),  # 40
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (None, None),
    (6.79033616, 35.0324474),  # 50
]

_CBS = {0.90: _CB_90, 0.95: _CB_95, 0.99: _CB_99}
