from typing import Any, Optional, Tuple, Union

import numpy as np
from pandas import DataFrame, Series
from scipy import stats as st

try:
    from scipy.stats._stats_py import _unequal_var_ttest_denom
except ImportError:  # Fallback for scipy<1.8.0
    from scipy.stats.stats import _unequal_var_ttest_denom

from statsmodels.stats.weightstats import _zconfint_generic, _zstat_generic

from spotify_confidence.analysis.confidence_utils import power_calculation
from spotify_confidence.analysis.constants import (
    ADJUSTED_ALPHA,
    ALPHA,
    CI_LOWER,
    CI_UPPER,
    DENOMINATOR,
    DIFFERENCE,
    FINAL_EXPECTED_SAMPLE_SIZE,
    INTERVAL_SIZE,
    NIM,
    NULL_HYPOTHESIS,
    NUMBER_OF_COMPARISONS,
    NUMERATOR,
    NUMERATOR_SUM_OF_SQUARES,
    ORDINAL_GROUP_COLUMN,
    ORIGINAL_POINT_ESTIMATE,
    POINT_ESTIMATE,
    PREFERENCE_TEST,
    SFX1,
    SFX2,
    STD_ERR,
    TWO_SIDED,
    VARIANCE,
)
from spotify_confidence.analysis.frequentist.sequential_bound_solver import (
    CalculationResult,
    ComputationState,
    bounds,
)


def sequential_bounds(
    t: np.ndarray, alpha: float, sides: int, state: Optional[ComputationState] = None
) -> CalculationResult:
    return bounds(t, alpha, rho=2, ztrun=8, sides=sides, max_nints=1000, state=state)


def point_estimate(df: DataFrame, **kwargs: Any) -> float:
    numerator = kwargs[NUMERATOR]
    denominator = kwargs[DENOMINATOR]
    if (df[denominator] == 0).any():
        raise ValueError("""Can't compute point estimate: denominator is 0""")
    return df[numerator] / df[denominator]


def variance(df: DataFrame, **kwargs: Any) -> float:
    numerator = kwargs[NUMERATOR]
    denominator = kwargs[DENOMINATOR]
    numerator_sumsq = kwargs[NUMERATOR_SUM_OF_SQUARES]
    binary = df[numerator_sumsq] == df[numerator]
    if binary.all():
        # This equals row[POINT_ESTIMATE]*(1-row[POINT_ESTIMATE]) when the data is binary,
        # and also gives a robust fallback in case it's not
        variance = df[numerator_sumsq] / df[denominator] - df[ORIGINAL_POINT_ESTIMATE] ** 2
    else:
        variance = (df[numerator_sumsq] - np.power(df[numerator], 2) / df[denominator]) / (df[denominator] - 1)
    if (variance < 0).any():
        raise ValueError("Computed variance is negative. Please check your inputs.")
    return variance


def std_err(df: DataFrame, **kwargs: Any) -> float:
    denominator = kwargs[DENOMINATOR]
    return np.sqrt(df[VARIANCE + SFX1] / df[denominator + SFX1] + df[VARIANCE + SFX2] / df[denominator + SFX2])


def add_point_estimate_ci(df: DataFrame, **kwargs: Any) -> DataFrame:
    denominator = kwargs[DENOMINATOR]
    interval_size = kwargs[INTERVAL_SIZE]
    df[CI_LOWER], df[CI_UPPER] = _zconfint_generic(
        mean=df[POINT_ESTIMATE],
        std_mean=np.sqrt(df[VARIANCE] / df[denominator]),
        alpha=1 - interval_size,
        alternative=TWO_SIDED,
    )
    return df


def p_value(df: DataFrame, **kwargs: Any) -> Series:
    _, p_value = _zstat_generic(
        value1=df[POINT_ESTIMATE + SFX2],
        value2=df[POINT_ESTIMATE + SFX1],
        std_diff=df[STD_ERR],
        alternative=df[PREFERENCE_TEST].values[0],
        diff=df[NULL_HYPOTHESIS],
    )
    return p_value


def ci(df: DataFrame, alpha_column: str, **kwargs: Any) -> Tuple[Series, Series]:
    return _zconfint_generic(
        mean=df[DIFFERENCE], std_mean=df[STD_ERR], alpha=df[alpha_column], alternative=df[PREFERENCE_TEST].values[0]
    )


def achieved_power(df: DataFrame, mde: float, alpha: float, **kwargs: Any) -> Union[int, float]:
    denominator = kwargs[DENOMINATOR]
    v1, v2 = df[VARIANCE + SFX1], df[VARIANCE + SFX2]
    n1, n2 = df[denominator + SFX1], df[denominator + SFX2]

    var_pooled = ((n1 - 1) * v1 + (n2 - 1) * v2) / (n1 + n2 - 2)

    return power_calculation(mde, var_pooled, alpha, n1, n2)


def compute_sequential_adjusted_alpha(df: DataFrame, **kwargs: Any):
    denominator = kwargs[DENOMINATOR]
    final_expected_sample_size_column = kwargs[FINAL_EXPECTED_SAMPLE_SIZE]
    ordinal_group_column = kwargs[ORDINAL_GROUP_COLUMN]
    n_comparisons = kwargs[NUMBER_OF_COMPARISONS]

    if not df.reset_index()[ordinal_group_column].is_unique:
        raise ValueError("Ordinal values cannot be duplicated")

    def adjusted_alphas_for_group(grp: DataFrame) -> Series:
        return (
            sequential_bounds(
                t=grp["sample_size_proportions"].values,
                alpha=grp[ALPHA].values[0] / n_comparisons,
                sides=2 if (grp[PREFERENCE_TEST] == TWO_SIDED).all() else 1,
            )
            .df.set_index(grp.index)
            .assign(
                **{
                    ADJUSTED_ALPHA: lambda df: df.apply(
                        lambda row: (
                            2 * (1 - st.norm.cdf(row["zb"]))
                            if (grp[PREFERENCE_TEST] == TWO_SIDED).all()
                            else 1 - st.norm.cdf(row["zb"])
                        ),
                        axis=1,
                    )
                }
            )
        )[["zb", ADJUSTED_ALPHA]]

    comparison_total_column = "comparison_total_" + denominator
    return Series(
        data=(
            df.assign(**{comparison_total_column: df[denominator + SFX1] + df[denominator + SFX2]})
            .assign(
                max_sample_size=lambda df: (
                    df[[comparison_total_column, final_expected_sample_size_column]].max(axis=1).max()
                )
            )
            .assign(sample_size_proportions=lambda df: df[comparison_total_column] / df["max_sample_size"])
            .pipe(adjusted_alphas_for_group)[ADJUSTED_ALPHA]
        ),
        name=ADJUSTED_ALPHA,
    )


def ci_width(
    z_alpha, binary, non_inferiority, hypothetical_effect, control_avg, control_var, control_count, treatment_count
) -> Union[Series, float]:
    treatment_var = _get_hypothetical_treatment_var(
        binary, non_inferiority, control_avg, control_var, hypothetical_effect
    )
    _, std_err = _unequal_var_ttest_denom(control_var, control_count, treatment_var, treatment_count)

    return 2 * z_alpha * std_err


def powered_effect(
    df: DataFrame,
    z_alpha: float,
    z_power: float,
    binary: bool,
    non_inferiority: bool,
    avg_column: float,
    var_column: float,
) -> Series:
    if binary and not non_inferiority:
        effect = _search_MDE_binary_vectorized(df, z_alpha, z_power, avg_column, var_column)
    else:
        treatment_var = _get_hypothetical_treatment_var(
            binary_metric=binary,
            non_inferiority=df[NIM] is not None,
            control_avg=df[avg_column],
            control_var=df[var_column],
            hypothetical_effect=0,
        )
        n2_partial = np.power((z_alpha + z_power), 2) * (df[var_column] / df["kappa"] + treatment_var)
        effect = np.sqrt(
            (1 / (df["current_number_of_units"] * df["proportion_of_total"])) * (n2_partial + df["kappa"] * n2_partial)
        )

    return effect


def _binary_required_n2(effect, control_avg, control_var, kappa, z_alpha, z_power):
    """Continuous (pre-ceiling) treatment arm size required for ``effect``."""
    treatment_var = _get_hypothetical_treatment_var(
        binary_metric=True,
        non_inferiority=False,
        control_avg=control_avg,
        control_var=control_var,
        hypothetical_effect=effect,
    )
    return np.power((z_alpha + z_power), 2) * (control_var / kappa + treatment_var) / np.power(effect, 2)


def _search_MDE_binary_vectorized(
    df: DataFrame, z_alpha: float, z_power: float, avg_column: str, var_column: str
) -> Series:
    """Vectorized replacement for the per-row bounded local search.

    The required treatment arm size ``n2(x)`` is strictly decreasing in the
    candidate effect ``x`` on ``(0, 1 - control_avg]`` (its derivative is
    negative over the whole interval), so the effect that powers the current
    sample size is the unique root of ``n2(x) = target``. Bisection over all
    rows simultaneously therefore returns the same solution as the scalar
    optimizer while avoiding hundreds of scalar optimizer calls per row.
    """
    control_avg = df[avg_column].to_numpy(dtype=float)
    control_var = df[var_column].to_numpy(dtype=float)
    kappa = df["kappa"].to_numpy(dtype=float)
    proportion_of_total = df["proportion_of_total"].to_numpy(dtype=float)
    current_number_of_units = df["current_number_of_units"].to_numpy(dtype=float)

    target_n2 = current_number_of_units * proportion_of_total / (1 + kappa)

    lower = np.full_like(control_avg, 1e-8)
    upper = 1 - control_avg
    # Corner case carried over from the scalar implementation: a degenerate
    # interval (control average at 1) leaves no feasible positive effect and
    # resolves straight to zero without entering the iteration.
    degenerate = upper <= lower
    lower = np.where(degenerate, upper, lower)
    active = ~degenerate

    for _ in range(60):
        mid = (lower + upper) / 2
        with np.errstate(divide="ignore", invalid="ignore"):
            n2 = _binary_required_n2(np.where(active, mid, 1.0), control_avg, control_var, kappa, z_alpha, z_power)
        too_large = n2 > target_n2
        lower = np.where(active & too_large, mid, lower)
        upper = np.where(active & ~too_large, mid, upper)

    return Series((lower + upper) / 2, index=df.index)


def required_sample_size(
    binary: Union[Series, bool],
    non_inferiority: Union[Series, bool],
    hypothetical_effect: Union[Series, float],
    control_avg: Union[Series, float],
    control_var: Union[Series, float],
    z_alpha: Optional[float] = None,
    kappa: Optional[float] = None,
    proportion_of_total: Optional[Union[Series, float]] = None,
    z_power: Optional[float] = None,
) -> Union[Series, float]:
    if kappa is None:
        raise ValueError("kappa is None, must be postive float")
    if proportion_of_total is None:
        raise ValueError("proportion_of_total is None, must be between 0 and 1")

    treatment_var = np.vectorize(_get_hypothetical_treatment_var)(
        binary, non_inferiority, control_avg, control_var, hypothetical_effect
    )

    n2 = _treatment_group_sample_size(
        z_alpha=z_alpha,
        z_power=z_power,
        hypothetical_effect=hypothetical_effect,
        control_var=control_var,
        treatment_var=treatment_var,
        kappa=kappa,
    )
    required_sample_size = np.ceil((n2 + n2 * kappa) / proportion_of_total)
    return required_sample_size


def _treatment_group_sample_size(
    z_alpha: Optional[Union[int, float]],
    z_power: Optional[Union[int, float]],
    hypothetical_effect: Union[Series, int, float],
    control_var: Union[Series, int, float],
    treatment_var: Union[Series, int, float, np.ndarray],
    kappa: float,
) -> Union[float, np.ndarray]:
    if z_alpha is None or z_power is None:
        raise ValueError("z_alpha and z_power must not be None")
    return np.ceil(np.power((z_alpha + z_power) / abs(hypothetical_effect), 2) * (control_var / kappa + treatment_var))


def _get_hypothetical_treatment_var(
    binary_metric: bool,
    non_inferiority: bool,
    control_avg: float,
    control_var: float,
    hypothetical_effect: float,
) -> float:
    if binary_metric and not non_inferiority:
        # For binary metrics, the variance can be derived from the average. However,
        # we do *not* do this for
        # non-inferiority tests because for non-inferiority tests, the basic assumption
        # is that the
        # mean of the control group and treatment group are identical.
        return (control_avg + hypothetical_effect) * (1 - (control_avg + hypothetical_effect))
    else:
        return control_var
