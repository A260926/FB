from types import MethodType
from warnings import warn

from scipy.stats import norm

import numpy as np
import pandas as pd

from . import common_args
from ..util import read_param_file, ResultDict, extract_group_names

from multiprocess import Pool, cpu_count
from itertools import combinations

CONST_RESULT_MSG = (
    "Constant values encountered, indicating model evaluations "
    "(or subset of evaluations) produced identical values."
)

# Upper bound on the number of entries in one bootstrap block (N * resamples).
# Caps the per-block temporaries at ~2 MiB (float64/int64), independent of
# ``num_resamples``.
_BOOT_ELEMENTS = 128 * 1024


def analyze(
    problem,
    Y,
    calc_second_order=True,
    num_resamples=100,
    conf_level=0.95,
    print_to_console=False,
    parallel=False,
    n_processors=None,
    keep_resamples=False,
    seed=None,
):
    """Perform Sobol Analysis on model outputs.

    Returns a dictionary with keys 'S1', 'S1_conf', 'ST', and 'ST_conf', where
    each entry is a list of size D (the number of parameters) containing the
    indices in the same order as the parameter file.  If calc_second_order is
    True, the dictionary also contains keys 'S2' and 'S2_conf'.

    There are several approaches to estimating sensitivity indices.
    The general approach is described in [1]. The implementation offered here
    follows [2] for first and total order indices, whereas estimation of
    second order sensitivities follows [3]. A noteworthy point is the
    improvement to reduce error rates in sensitivity estimation is introduced
    in [4].

    Notes
    -----
    Compatible with:
        `saltelli` : :func:`SALib.sample.saltelli.sample`
        `sobol` : :func:`SALib.sample.sobol.sample`


    Examples
    --------
    >>> X = saltelli.sample(problem, 512)
    >>> Y = Ishigami.evaluate(X)
    >>> Si = sobol.analyze(problem, Y, print_to_console=True)


    Parameters
    ----------
    problem : dict
        The problem definition
    Y : numpy.array
        A NumPy array containing the model outputs
    calc_second_order : bool
        Calculate second-order sensitivities (default True)
        A warning is issued when `calc_second_order` is True and the
        problem has fewer than 3 parameters (or groups), as second-order
        indices carry no information beyond the first- and total-order
        indices in that case.
    num_resamples : int
        The number of resamples (default 100)
    conf_level : float
        The confidence interval level (default 0.95)
    print_to_console : bool
        Print results directly to console (default False)
    parallel : bool
        Perform analysis in parallel if True
    n_processors : int
        Number of parallel processes (only used if parallel is True)
    keep_resamples : bool
        Whether or not to store intermediate resampling results (default False)
    seed : int
        Seed to generate a random number

    References
    ----------
    1. Sobol, I. M. (2001).
       Global sensitivity indices for nonlinear
       mathematical models and their Monte Carlo estimates.
       Mathematics and Computers in Simulation, 55(1-3):271-280,
       doi:10.1016/S0378-4754(00)00270-6.

    2. Saltelli, A., P. Annoni, I. Azzini, F. Campolongo, M. Ratto, and
       S. Tarantola (2010).
       Variance based sensitivity analysis of model output. Design and
       estimator for the total sensitivity index.
       Computer Physics Communications, 181(2):259-270,
       doi:10.1016/j.cpc.2009.09.018.

    3. Saltelli, A. (2002).
       Making best use of model evaluations to compute sensitivity indices.
       Computer Physics Communications, 145(2):280-297
       doi:10.1016/S0010-4655(02)00280-1.

    4. Sobol', I. M., Tarantola, S., Gatelli, D., Kucherenko, S. S., &
       Mauntz, W. (2007).
       Estimating the approximation error when fixing unessential factors in global
       sensitivity analysis.
       Reliability Engineering & System Safety, 92(7), 957-960.
       https://doi.org/10.1016/j.ress.2006.07.001
    """
    if seed is not None:
        # Set seed to ensure CIs are the same
        master_seed = np.random.SeedSequence(seed)
    else:
        master_seed = np.random.SeedSequence()

    Y = np.asarray(Y, dtype=np.float64)

    # Determine if groups are defined and adjusting the number
    # of rows in the cross-sampled matrix accordingly
    _, D = extract_group_names(problem)

    if calc_second_order and Y.size % (2 * D + 2) == 0:
        N = int(Y.size / (2 * D + 2))
    elif not calc_second_order and Y.size % (D + 2) == 0:
        N = int(Y.size / (D + 2))
    else:
        raise RuntimeError(
            """
        Incorrect number of samples in model output file.
        Confirm that calc_second_order matches option used during sampling."""
        )

    # D is group-adjusted by extract_group_names above, so grouped problems
    # are keyed on the number of groups, matching the sampling side (Dg).
    if calc_second_order and D < 3:
        warn(
            "Second-order indices are not informative with fewer than "
            f"3 parameters (or groups); got {D}. "
            "Consider setting `calc_second_order=False`.",
            stacklevel=2,
        )

    if not 0 < conf_level < 1:
        raise RuntimeError("Confidence level must be between 0-1.")

    S = create_Si_dict(D, num_resamples, keep_resamples, calc_second_order)

    # Normalize the model output.
    # Estimates of the Sobol' indices can be biased for non-centered outputs
    # so we center here by normalizing with the standard deviation.
    # Other approaches opt to subtract the mean.
    y_std = Y.std()
    if not y_std > np.finfo(float).eps:
        # A constant model output yields zero indices and zero intervals.
        warn(CONST_RESULT_MSG)
        for j, k in _pair_index(D, calc_second_order):
            S["S2"][j, k] = 0.0
            S["S2_conf"][j, k] = 0.0
        return _finalize(S, problem, print_to_console)

    Y = (Y - Y.mean()) / y_std
    A, B, AB, BA = separate_output_values(Y, D, N, calc_second_order)
    Z = norm.ppf(0.5 + conf_level / 2)

    # The bootstrap resample mean of any estimator ``mean(g)`` is
    # ``(g @ counts) / N``, so it is enough to keep the per-row integrand
    # vectors. They are built once, instead of rebuilding ``B * (AB - A)``
    # (and friends) for every resample block.
    pair_index = _pair_index(D, calc_second_order)
    S1_g = np.empty((N, D))
    ST_g = np.empty((N, D))
    S2_g = np.empty((N, len(pair_index)))
    for j in range(D):
        S1_g[:, j] = B * (AB[:, j] - A)
        ST_g[:, j] = 0.5 * (A - AB[:, j]) ** 2
    for p, (j, k) in enumerate(pair_index):
        S2_g[:, p] = BA[:, j] * AB[:, k] - A * B
    # Terms of the per-resample variance of r_[A, B].
    boot_u = A + B
    boot_v = A * A + B * B

    # Point estimates: unchanged from the historical implementation.
    for j in range(D):
        S["S1"][j] = first_order(A, AB[:, j], B)
        S["ST"][j] = total_order(A, AB[:, j], B)
    for j, k in pair_index:
        S["S2"][j, k] = second_order(A, AB[:, j], AB[:, k], BA[:, j], B)

    # Bootstrap resamples are generated and consumed one block at a time so
    # that a full (N, num_resamples) count matrix never has to be
    # materialised. Each block gets its own deterministic child seed, which
    # keeps seeded results reproducible and makes the serial and parallel
    # code paths produce identical numbers.
    block_len = _bootstrap_block_len(N)
    n_blocks = max(1, -(-num_resamples // block_len))
    children = master_seed.spawn(n_blocks)
    lengths = [
        min(block_len, num_resamples - i * block_len) for i in range(n_blocks)
    ]

    if parallel:
        tasks = [(child, n) for child, n in zip(children, lengths)]
        if n_processors is None:
            n_processors = min(cpu_count(), len(tasks))
        n_processors = max(1, min(n_processors, len(tasks)))
        # The estimator integrands are shared with the workers once, through
        # the initializer, instead of being pickled with every task.
        pool = Pool(
            n_processors,
            initializer=_init_worker,
            initargs=(S1_g, ST_g, S2_g, boot_u, boot_v, pair_index),
        )
        # imap yields blocks in task order, so the resample order is preserved.
        block_results = pool.imap(_worker_bootstrap_block, tasks)
    else:
        pool = None
        block_results = (
            _bootstrap_block(
                S1_g, ST_g, S2_g, boot_u, boot_v, pair_index, (child, n)
            )
            for child, n in zip(children, lengths)
        )

    stats_s1 = _BlockStats(D)
    stats_st = _BlockStats(D)
    stats_s2 = _BlockStats(len(pair_index))
    pos = 0
    try:
        for block, n in zip(block_results, lengths):
            stats_s1.update(block["s1"])
            stats_st.update(block["st"])
            if pair_index:
                stats_s2.update(block["s2"])
            if keep_resamples:
                S["S1_conf_all"][pos : pos + n, :] = block["s1"]
                S["ST_conf_all"][pos : pos + n, :] = block["st"]
            pos += n
    finally:
        if pool is not None:
            pool.close()
            pool.join()

    S["S1_conf"] = Z * stats_s1.std()
    S["ST_conf"] = Z * stats_st.std()
    if pair_index:
        s2_std = stats_s2.std()
        for p, (j, k) in enumerate(pair_index):
            S["S2_conf"][j, k] = Z * s2_std[p]

    return _finalize(S, problem, print_to_console)


def _pair_index(D, calc_second_order):
    """Upper-triangular (j, k) parameter pairs, or an empty list."""
    if not calc_second_order:
        return []
    return [(j, k) for j in range(D) for k in range(j + 1, D)]


def _finalize(S, problem, print_to_console):
    """Attach problem context and printing/to_df helpers to a result dict."""
    S.problem = problem
    S.to_df = MethodType(to_df, S)

    if print_to_console:
        res = S.to_df()
        for df in res:
            print(df)

    return S


def first_order(A, AB, B):
    """
    First order estimator following Saltelli et al. 2010 CPC, normalized by
    sample variance
    """
    y = np.r_[A, B]
    if np.ptp(y) <= np.finfo(float).eps:
        warn(CONST_RESULT_MSG)
        return np.zeros(y.shape[1:], dtype=np.float64)

    y_var = np.var(y, axis=0)
    return np.divide(
        np.mean(B * (AB - A), axis=0),
        y_var,
        out=np.zeros_like(y_var, dtype=np.float64),
        where=y_var > np.finfo(float).eps,
    )


def total_order(A, AB, B):
    """
    Total order estimator following Saltelli et al. 2010 CPC, normalized by
    sample variance
    """
    y = np.r_[A, B]
    if np.ptp(y) <= np.finfo(float).eps:
        warn(CONST_RESULT_MSG)
        return np.zeros(y.shape[1:], dtype=np.float64)

    y_var = np.var(y, axis=0)
    return np.divide(
        0.5 * np.mean((A - AB) ** 2, axis=0),
        y_var,
        out=np.zeros_like(y_var, dtype=np.float64),
        where=y_var > np.finfo(float).eps,
    )


def second_order(A, ABj, ABk, BAj, B):
    """Second order estimator following Saltelli 2002"""
    y = np.r_[A, B]
    if np.ptp(y) <= np.finfo(float).eps:
        warn(CONST_RESULT_MSG)
        return np.zeros(y.shape[1:], dtype=np.float64)

    y_var = np.var(y, axis=0)
    Vjk = np.divide(
        np.mean(BAj * ABk - A * B, axis=0),
        y_var,
        out=np.zeros_like(y_var, dtype=np.float64),
        where=y_var > np.finfo(float).eps,
    )
    Sj = first_order(A, ABj, B)
    Sk = first_order(A, ABk, B)

    return Vjk - Sj - Sk


def create_Si_dict(
    D: int, num_resamples: int, keep_resamples: bool, calc_second_order: bool
):
    """initialize empty dict to store sensitivity indices"""
    S = ResultDict((k, np.zeros(D)) for k in ("S1", "S1_conf", "ST", "ST_conf"))

    if keep_resamples:
        # Create entries to store intermediate resampling results
        S["S1_conf_all"] = np.zeros((num_resamples, D))
        S["ST_conf_all"] = np.zeros((num_resamples, D))

    if calc_second_order:
        S["S2"] = np.full((D, D), np.nan)
        S["S2_conf"] = np.full((D, D), np.nan)

    return S


def separate_output_values(Y, D, N, calc_second_order):
    AB = np.zeros((N, D))
    BA = np.zeros((N, D)) if calc_second_order else None
    step = 2 * D + 2 if calc_second_order else D + 2

    A = Y[0 : Y.size : step]
    B = Y[(step - 1) : Y.size : step]
    for j in range(D):
        AB[:, j] = Y[(j + 1) : Y.size : step]
        if calc_second_order:
            BA[:, j] = Y[(j + 1 + D) : Y.size : step]

    return A, B, AB, BA


def _bootstrap_counts(r):
    """Count matrix ``C[i, n]`` of draws of row ``n`` in resample ``i``.

    ``r`` has shape ``(R, N)``; the returned matrix is ``(R, N)`` and
    contiguous, so ``C @ g`` gives the resampled sum of ``g`` for every
    resample. Counts are accumulated one resample at a time, so the only
    temporary is O(N) rather than O(N*R); ``R`` is still bounded by
    :func:`_bootstrap_block_len` to keep the ``C`` matrix itself small.
    """
    R, N = r.shape
    C = np.empty((R, N), dtype=np.float64)
    for i in range(R):
        C[i] = np.bincount(r[i], minlength=N)
    return C


def _bootstrap_block(S1_g, ST_g, S2_g, boot_u, boot_v, pair_index, task):
    """Resample one block of bootstrap indices.

    ``S1_g``/``ST_g``/``S2_g`` hold the per-row integrands of the first-,
    total- and second-order estimators. ``boot_u``/``boot_v`` hold the terms
    of the per-resample variance of ``r_[A, B]``. ``task`` is
    ``(child_seed, block_len)``. Returned arrays are indexed
    ``[resample, parameter]``.
    """
    child_seed, block_len = task
    N = S1_g.shape[0]
    r = np.random.default_rng(child_seed).integers(N, size=(block_len, N))
    C = _bootstrap_counts(r)

    # Per-resample variance of r_[A, B]. The historical implementation used
    # the full-sample variance for every resample, which understates the
    # resampling variability (and hence the confidence intervals) whenever a
    # resample's variance exceeds the full-sample value.
    mean = (C @ boot_u) / (2 * N)
    y_var = (C @ boot_v) / (2 * N) - mean * mean

    def _ratio(g):
        return np.divide(
            (C @ g) / N,
            y_var[:, None],
            out=np.zeros((block_len, g.shape[1]), dtype=np.float64),
            where=y_var[:, None] > np.finfo(float).eps,
        )

    s1 = _ratio(S1_g)
    st = _ratio(ST_g)
    out = {"s1": s1, "st": st}
    if S2_g.shape[1]:
        vjk = _ratio(S2_g)
        out["s2"] = (
            vjk - s1[:, [j for j, _ in pair_index]] - s1[:, [k for _, k in pair_index]]
        )
    return out


def _bootstrap_block_len(N):
    """Number of bootstrap resamples to process at once.

    Bounds the size of the temporary count matrix, which is O(N * block), so
    peak memory stays small regardless of the requested ``num_resamples``.
    """
    return max(1, _BOOT_ELEMENTS // max(1, N))


# Per-process cache of the estimator integrands used by `_worker_bootstrap_block`.
_WORKER_STATE = {}


def _init_worker(S1_g, ST_g, S2_g, boot_u, boot_v, pair_index):
    _WORKER_STATE["args"] = (S1_g, ST_g, S2_g, boot_u, boot_v, pair_index)


def _worker_bootstrap_block(task):
    return _bootstrap_block(*_WORKER_STATE["args"], task)


class _BlockStats:
    """Chan-style streaming mean/variance over blocks of resampled values.

    ``block`` is indexed ``[resample, variable]``. Keeps only per-variable
    running sums, so the full resample matrix is never required after a block
    has been consumed.
    """

    def __init__(self, n_vars):
        self.n = 0
        self.mean = np.zeros(n_vars)
        self.m2 = np.zeros(n_vars)

    def update(self, block):
        m = block.shape[0]
        if m == 0:
            return
        block_mean = block.mean(axis=0)
        block_m2 = ((block - block_mean) ** 2).sum(axis=0)
        new_n = self.n + m
        delta = block_mean - self.mean
        self.mean += delta * m / new_n
        self.m2 += block_m2 + delta**2 * self.n * m / new_n
        self.n = new_n

    def std(self):
        if self.n <= 1:
            # Matches numpy's ``std(ddof=1)`` for a single observation: NaN.
            return np.full_like(self.mean, np.nan)
        return np.sqrt(self.m2 / (self.n - 1))



def Si_to_pandas_dict(S_dict):
    """Convert Si information into Pandas DataFrame compatible dict.


    Examples
    --------
    >>> X = saltelli.sample(problem, 512)
    >>> Y = Ishigami.evaluate(X)
    >>> Si = sobol.analyze(problem, Y, print_to_console=True)
    >>> T_Si, first_Si, (idx, second_Si) = sobol.Si_to_pandas_dict(Si, problem)


    Parameters
    ----------
    S_dict : ResultDict
        Sobol sensitivity indices

    Returns
    -------
    tuple : of total, first, and second order sensitivities.
            Total and first order are dicts.
            Second order sensitivities contain a tuple of parameter name
            combinations for use as the DataFrame index and second order
            sensitivities.
            If no second order indices found, then returns tuple of
            (None, None)
    """
    total_order = {"ST": S_dict["ST"], "ST_conf": S_dict["ST_conf"]}
    first_order = {"S1": S_dict["S1"], "S1_conf": S_dict["S1_conf"]}

    idx = None
    second_order = None
    if "S2" in S_dict:
        names, _ = extract_group_names(S_dict.problem)

        if len(names) > 2:
            idx = list(combinations(names, 2))
        else:
            idx = (names,)

        second_order = {
            "S2": [S_dict["S2"][names.index(i[0]), names.index(i[1])] for i in idx],
            "S2_conf": [
                S_dict["S2_conf"][names.index(i[0]), names.index(i[1])] for i in idx
            ],
        }
    return total_order, first_order, (idx, second_order)


def to_df(self):
    """Conversion method to Pandas DataFrame. To be attached to ResultDict.

    Returns
    -------
    List : of Pandas DataFrames in order of Total, First, Second

    Examples
    --------
    >>> Si = sobol.analyze(problem, Y, print_to_console=True)
    >>> total_Si, first_Si, second_Si = Si.to_df()
    """
    total, first, (idx, second) = Si_to_pandas_dict(self)

    names, _ = extract_group_names(self.problem)

    ret = [pd.DataFrame(total, index=names), pd.DataFrame(first, index=names)]

    if second:
        ret += [pd.DataFrame(second, index=idx)]

    return ret


def cli_parse(parser):
    parser.add_argument(
        "--max-order",
        type=int,
        required=False,
        default=2,
        choices=[1, 2],
        help="Maximum order of sensitivity indices to " "calculate",
    )
    parser.add_argument(
        "-r",
        "--resamples",
        type=int,
        required=False,
        default=100,
        help="Number of bootstrap resamples for Sobol " "confidence intervals",
    )
    parser.add_argument(
        "--parallel",
        action="store_true",
        help="Makes " "use of parallelization.",
        dest="parallel",
    )
    parser.add_argument(
        "--processors",
        type=int,
        required=False,
        default=None,
        help="Number of processors to be used with the " + "parallel option.",
        dest="n_processors",
    )
    return parser


def cli_action(args):
    problem = read_param_file(args.paramfile)
    Y = np.loadtxt(
        args.model_output_file, delimiter=args.delimiter, usecols=(args.column,)
    )

    analyze(
        problem,
        Y,
        (args.max_order == 2),
        num_resamples=args.resamples,
        print_to_console=True,
        parallel=args.parallel,
        n_processors=args.n_processors,
        seed=args.seed,
    )


if __name__ == "__main__":
    common_args.run_cli(cli_parse, cli_action)
