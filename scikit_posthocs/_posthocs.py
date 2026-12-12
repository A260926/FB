import inspect
import itertools as it
import warnings
import operator
from typing import Optional, Union, Literal
import numpy as np
from numpy.typing import ArrayLike
import scipy.stats as ss
from scipy import integrate, special
from pandas import DataFrame, Series, MultiIndex, concat


def __numeric_array(values: Series) -> np.ndarray:
    """Expose nullable numeric data without object arrays or integer rounding."""
    dtype = getattr(values.dtype, "numpy_dtype", None)
    if dtype is None:
        return values.to_numpy()
    if dtype.kind in "biu" and values.hasnans:
        dtype = float
    return values.to_numpy(dtype=dtype, na_value=np.nan)


def __validate_n_permutations(value: int, name: str) -> int:
    """Normalize integer counts without silently accepting booleans or floats."""
    message = f"{name} must be a positive integer"
    if isinstance(value, (bool, np.bool_)):
        raise ValueError(message)  # noqa: TRY004 -- consistent error for all invalid counts
    try:
        count = operator.index(value)
    except TypeError:
        raise ValueError(message) from None
    if count < 1:
        raise ValueError(message)
    return count


def __convert_to_df(
    a: Union[list, np.ndarray, DataFrame],
    val_col: Optional[str] = "vals",
    group_col: Optional[str] = "groups",
    val_id: Optional[int] = None,
    group_id: Optional[int] = None,
) -> tuple[DataFrame, str, str]:
    """Hidden helper method to create a DataFrame with input data for further
    processing.

    Parameters
    ----------
    a : Union[list, np.ndarray, DataFrame]
        An array, any object exposing array interface or a pandas DataFrame.
        Array must be two-dimensional. Second dimension may vary, i.e. groups
        may have different lengths.

    val_col : str, optional
        Name of a DataFrame column that contains dependent variable values
        (test or response variable). Values should have a non-nominal scale.
        Must be specified if `a` is a pandas DataFrame object.

    group_col : str, optional
        Name of a DataFrame column that contains independent variable values
        (grouping or predictor variable). Values should have a nominal scale
        (categorical). Must be specified if `a` is a pandas DataFrame object.

    val_id : int, optional
        Index of a column that contains dependent variable values (test or
        response variable). Should be specified if a NumPy ndarray is used as an
        input. It will be inferred from data, if not specified.

    group_id : int, optional
        Index of a column that contains independent variable values (grouping or
        predictor variable). Should be specified if a NumPy ndarray is used as
        an input. It will be inferred from data, if not specified.

    Returns
    -------
    tuple[DataFrame, str, str]
        Returns a tuple of DataFrame and two strings:
        - DataFrame with input data, `val_col` column contains numerical values
          and `group_col` column contains categorical values.
        - Name of a DataFrame column that contains dependent variable values
          (test or response variable).
        - Name of a DataFrame column that contains independent variable values
          (grouping or predictor variable).

    Notes
    -----
    Inferrence algorithm for determining `val_id` and `group_id` args is rather
    simple, so it is better to specify them explicitly to prevent errors.
    A two-by-two array without explicit column positions is treated as two
    samples with two observations each.
    """
    if group_col is None:
        group_col = "groups"
    if val_col is None:
        val_col = "vals"

    if isinstance(a, DataFrame):
        if not {group_col, val_col}.issubset(a.columns):
            raise ValueError("Specify correct column names using `group_col` and `val_col` args")
        x = a.loc[:, [val_col, group_col]].copy()
        x = x.dropna(subset=[group_col])
        return x, val_col, group_col

    elif isinstance(a, list) or (
        isinstance(a, np.ndarray)
        and (
            not a.shape.count(2)
            or (a.shape[0] == 2 and a.shape[1] != 2)
            or (a.shape == (2, 2) and val_id is None and group_id is None)
        )
    ):
        grps_len = map(len, a)
        grps = list(it.chain(*[[i + 1] * grp_len for i, grp_len in enumerate(grps_len)]))
        vals = list(it.chain(*a))

        return DataFrame({val_col: vals, group_col: grps}), val_col, group_col

    elif isinstance(a, np.ndarray):
        # cols ids not defined
        # trying to infer
        if val_id is None or group_id is None:
            if np.argmax(a.shape):
                a = a.T

            ax = [np.unique(a[:, 0]).size, np.unique(a[:, 1]).size]

            if np.diff(ax).item():
                __val_col = np.argmax(ax)
                __group_col = np.argmin(ax)
            else:
                raise ValueError(
                    "Cannot infer input format.\nPlease specify `val_id` and `group_id` args"
                )

            cols = {__val_col: val_col, __group_col: group_col}
        else:
            cols = {val_id: val_col, group_id: group_col}

        cols_vals = [v for _, v in sorted(cols.items())]
        return DataFrame(a, columns=cols_vals).dropna(), val_col, group_col


def posthoc_nemenyi(
    a: Union[list, np.ndarray, DataFrame],
    val_col: Optional[str] = None,
    group_col: Optional[str] = None,
    dist: str = "chi",
    sort: bool = True,
) -> DataFrame:
    """Post hoc pairwise test for multiple comparisons of mean rank sums
    (Nemenyi's test). May be used after Kruskal-Wallis one-way analysis of
    variance by ranks to do pairwise comparisons [1]_.

    Parameters
    ----------
    a : array_like or pandas DataFrame object
        An array, any object exposing the array interface or a pandas
        DataFrame. Array must be two-dimensional. Second dimension may vary,
        i.e. groups may have different lengths.

    val_col : str, optional
        Name of a DataFrame column that contains dependent variable values (test
        or response variable). Values should have a non-nominal scale. Must be
        specified if `a` is a pandas DataFrame object.

    group_col : str, optional
        Name of a DataFrame column that contains independent variable values
        (grouping or predictor variable). Values should have a nominal scale
        (categorical). Must be specified if `a` is a pandas DataFrame object.

    dist : str, optional
        Method for determining the p value. The default distribution is "chi"
        (chi-squared), else "tukey" (studentized range).

    sort : bool, optional
        Specifies whether to sort DataFrame by group_col or not. Recommended
        unless you sort your data manually.

    Returns
    -------
    result : pandas.DataFrame
        P values.

    Warns
    -----
    UserWarning
        If ``dist="tukey"`` is requested for data containing ties, because
        Tukey p values are not corrected for ties.

    Notes
    -----
    A tie correction is applied when ``dist="chi"``. Tukey p values are not
    corrected for ties. Rows with a missing value or group label are excluded
    before ranking and counting.

    References
    ----------
    .. [1] Lothar Sachs (1997), Angewandte Statistik. Berlin: Springer.
        Pages: 395-397, 662-664.

    Examples
    --------
    >>> import numpy as np
    >>> import scikit_posthocs as sp
    >>> x = [[1,2,3,5,1], [12,31,54, np.nan], [10,12,6,74,11]]
    >>> sp.posthoc_nemenyi(x)
    """

    x, _val_col, _group_col = __convert_to_df(a, val_col, group_col)
    x = x.dropna(subset=[_val_col, _group_col])
    x = x.sort_values(by=[_group_col, _val_col], ascending=True) if sort else x

    n = len(x.index)
    x_groups_unique = x[_group_col].unique()
    x_len = x_groups_unique.size
    x_lens = x.groupby(_group_col, observed=True)[_val_col].count()

    ranks = x[_val_col].rank()
    x_ranks_avg = ranks.groupby(x[_group_col], observed=True).mean()

    # ties
    vals = ranks.value_counts(sort=False).to_numpy()
    tie_sum = np.sum(vals**3 - vals)
    tie_sum = 0 if not tie_sum else tie_sum
    x_ties = np.min([1.0, 1.0 - tie_sum / (n**3.0 - n)])

    vs = np.zeros((x_len, x_len))
    tri_upper = np.triu_indices(vs.shape[0], 1)
    tri_lower = np.tril_indices(vs.shape[0], -1)
    vs[:, :] = 0

    group_lens = x_lens.reindex(x_groups_unique).to_numpy()
    rank_means = x_ranks_avg.reindex(x_groups_unique).to_numpy()
    diff = np.abs(rank_means[tri_upper[0]] - rank_means[tri_upper[1]])
    B = 1.0 / group_lens[tri_upper[0]] + 1.0 / group_lens[tri_upper[1]]
    A = n * (n + 1.0) / 12.0

    if dist == "chi":
        vs[tri_upper] = ss.chi2.sf(diff**2.0 / (A * B * x_ties), x_len - 1)

    elif dist == "tukey":
        if x_ties < 1.0:
            warnings.warn(
                "Ties are present; Tukey p-values are not corrected for ties.",
                UserWarning,
                stacklevel=2,
            )
        q_values = diff / np.sqrt(A * B)
        vs[tri_upper] = ss.studentized_range.sf(q_values * np.sqrt(2.0), x_len, np.inf)

    vs[tri_lower] = np.transpose(vs)[tri_lower]
    np.fill_diagonal(vs, 1)

    return DataFrame(vs, index=x_groups_unique, columns=x_groups_unique)


def posthoc_dscf(
    a: Union[list, np.ndarray, DataFrame],
    val_col: Optional[str] = None,
    group_col: Optional[str] = None,
    sort: bool = False,
) -> DataFrame:
    """Dwass, Steel, Critchlow and Fligner all-pairs comparison test for a
    one-factorial layout with non-normally distributed residuals. As opposed to
    the all-pairs comparison procedures that depend on Kruskal ranks, the DSCF
    test is basically an extension of the U-test as re-ranking is conducted for
    each pairwise test [1]_, [2]_, [3]_.

    Parameters
    ----------
    a : Union[list, np.ndarray, DataFrame]
        An array, any object exposing the array interface or a pandas
        DataFrame.

    val_col : str, optional
        Name of a DataFrame column that contains dependent variable values (test
        or response variable). Values should have a non-nominal scale. Must be
        specified if `a` is a pandas DataFrame object.

    group_col : str, optional
        Name of a DataFrame column that contains independent variable values
        (grouping or predictor variable). Values should have a nominal scale
        (categorical). Must be specified if `a` is a pandas DataFrame object.

    sort : bool, optional
        If True, sort data by block and group columns.

    Returns
    -------
    result : pandas.DataFrame
        P values.

    Notes
    -----
    The p values are computed from the Tukey-distribution.

    References
    ----------
    .. [1] Douglas, C. E., Fligner, A. M. (1991) On distribution-free multiple
        comparisons in the one-way analysis of variance, Communications in
        Statistics - Theory and Methods, 20, 127-139.

    .. [2] Dwass, M. (1960) Some k-sample rank-order tests. In Contributions to
        Probability and Statistics, Edited by: I. Olkin, Stanford: Stanford
        University Press.

    .. [3] Steel, R. G. D. (1960) A rank sum test for comparing all pairs of
        treatments, Technometrics, 2, 197-207.

    Examples
    --------
    >>> import scikit_posthocs as sp
    >>> import pandas as pd
    >>> x = pd.DataFrame({"a": [1,2,3,5,1], "b": [12,31,54,62,12], "c": [10,12,6,74,11]})
    >>> x = x.melt(var_name='groups', value_name='values')
    >>> sp.posthoc_dscf(x, val_col='values', group_col='groups')
    """
    x, _val_col, _group_col = __convert_to_df(a, val_col, group_col)
    x = x.sort_values(by=[_group_col], ascending=True) if sort else x
    groups = x[_group_col].unique()
    x_grouped = x.groupby(_group_col, observed=True)[_val_col]
    samples = [__numeric_array(x_grouped.get_group(group).dropna()) for group in groups]
    k = groups.size

    def compare(i, j):
        left = samples[i]
        right = samples[j]
        ni = left.size
        nj = right.size
        ranks = ss.rankdata(np.concatenate((left, right)), method="average")
        ri = ranks[:ni].sum()
        rj = ranks[ni:].sum()
        u = np.array(
            [
                nj * ni + nj * (nj + 1) / 2.0 - rj,
                nj * ni + ni * (ni + 1) / 2.0 - ri,
            ]
        )
        u_min = np.min(u)
        s = ni + nj
        tie_counts = np.unique(ranks, return_counts=True)[1]
        ties = np.sum((tie_counts**3 - tie_counts) / 12.0)
        var = (nj * ni / (s * (s - 1.0))) * ((s**3 - s) / 12.0 - ties)
        p = np.sqrt(2.0) * (u_min - nj * ni / 2.0) / np.sqrt(var)
        return p

    vs = np.zeros((k, k))
    tri_upper = np.triu_indices(vs.shape[0], 1)
    tri_lower = np.tril_indices(vs.shape[0], -1)
    vs[:, :] = 0

    combs = it.combinations(range(k), 2)

    for i, j in combs:
        vs[i, j] = compare(i, j)

    vs[tri_upper] = ss.studentized_range.sf(np.abs(vs[tri_upper]), k, np.inf)
    vs[tri_lower] = np.transpose(vs)[tri_lower]

    np.fill_diagonal(vs, 1)
    return DataFrame(vs, index=groups, columns=groups)


