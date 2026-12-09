from typing import Any, List, Optional

import numpy as np
from pandas import DataFrame, Series
from scipy import stats as st
from statsmodels.stats.multitest import multipletests

from spotify_confidence.analysis.confidence_utils import groupbyApply
from spotify_confidence.analysis.constants import (
    ADJUSTED_ALPHA,
    ADJUSTED_ALPHA_POWER_SAMPLE_SIZE,
    ADJUSTED_LOWER,
    ADJUSTED_P,
    ADJUSTED_POWER,
    ADJUSTED_UPPER,
    ALPHA,
    BONFERRONI,
    BONFERRONI_DO_NOT_COUNT_NON_INFERIORITY,
    BONFERRONI_ONLY_COUNT_TWOSIDED,
    BOOTSTRAP,
    CI_LOWER,
    CI_UPPER,
    CORRECTION_METHOD,
    CORRECTION_METHODS_THAT_REQUIRE_METRIC_INFO,
    DIFFERENCE,
    FDR_BH,
    FDR_BY,
    FDR_TSBH,
    FDR_TSBKY,
    FINAL_EXPECTED_SAMPLE_SIZE,
    HOLM,
    HOLM_SIDAK,
    HOMMEL,
    INTERVAL_SIZE,
    IS_SIGNIFICANT,
    METHOD,
    NIM,
    NULL_HYPOTHESIS,
    NUMBER_OF_COMPARISONS,
    ORDINAL_GROUP_COLUMN,
    P_VALUE,
    POWER,
    PREFERENCE,
    PREFERENCE_TEST,
    SIDAK,
    SIMES_HOCHBERG,
    SPOT_1,
    SPOT_1_FDR_BH,
    SPOT_1_FDR_BY,
    SPOT_1_FDR_TSBH,
    SPOT_1_FDR_TSBKY,
    SPOT_1_HOLM,
    SPOT_1_HOLM_SIDAK,
    SPOT_1_HOMMEL,
    SPOT_1_SIDAK,
    SPOT_1_SIMES_HOCHBERG,
    STD_ERR,
    TWO_SIDED,
    TTEST,
    ZTEST,
    ZTESTLINREG,
)
from spotify_confidence.analysis.frequentist.confidence_computers import confidence_computers

# Correction methods whose adjusted p-values are computed jointly with
# statsmodels' multipletests rather than from a simple per-row Bonferroni factor.
STEPWISE_AND_FDR_METHODS = [
    HOLM,
    HOMMEL,
    SIMES_HOCHBERG,
    SIDAK,
    HOLM_SIDAK,
    FDR_BH,
    FDR_BY,
    FDR_TSBH,
    FDR_TSBKY,
    SPOT_1_HOLM,
    SPOT_1_HOMMEL,
    SPOT_1_SIMES_HOCHBERG,
    SPOT_1_SIDAK,
    SPOT_1_HOLM_SIDAK,
    SPOT_1_FDR_BH,
    SPOT_1_FDR_BY,
    SPOT_1_FDR_TSBH,
    SPOT_1_FDR_TSBKY,
]

# Methods for which a single per-comparison adjusted alpha (Bonferroni style)
# fully describes the correction.
BONFERRONI_FAMILY_METHODS = [
    BONFERRONI,
    BONFERRONI_ONLY_COUNT_TWOSIDED,
    BONFERRONI_DO_NOT_COUNT_NON_INFERIORITY,
    SPOT_1,
]


def get_num_comparisons(
    df: DataFrame,
    correction_method: str,
    number_of_level_comparisons: int,
    groupby: List[str],
    metric_column: Optional[str],
    treatment_column: Optional[str],
    single_metric: bool,
    segments: List[str],
) -> int:
    if correction_method == BONFERRONI:
        return max(
            1,
            number_of_level_comparisons * df.assign(_dummy_=1).groupby(groupby + ["_dummy_"], sort=False).ngroups,
        )
    elif correction_method == BONFERRONI_ONLY_COUNT_TWOSIDED:
        return max(
            number_of_level_comparisons
            * df.query(f'{PREFERENCE_TEST} == "{TWO_SIDED}"')
            .assign(_dummy_=1)
            .groupby(groupby + ["_dummy_"], sort=False)
            .ngroups,
            1,
        )
    elif correction_method in [
        HOLM,
        HOMMEL,
        SIMES_HOCHBERG,
        SIDAK,
        HOLM_SIDAK,
        FDR_BH,
        FDR_BY,
        FDR_TSBH,
        FDR_TSBKY,
    ]:
        return 1
    elif correction_method in [
        BONFERRONI_DO_NOT_COUNT_NON_INFERIORITY,
        SPOT_1,
        SPOT_1_HOLM,
        SPOT_1_HOMMEL,
        SPOT_1_SIMES_HOCHBERG,
        SPOT_1_SIDAK,
        SPOT_1_HOLM_SIDAK,
        SPOT_1_FDR_BH,
        SPOT_1_FDR_BY,
        SPOT_1_FDR_TSBH,
        SPOT_1_FDR_TSBKY,
    ]:
        if metric_column is None or treatment_column is None:
            return max(
                1,
                number_of_level_comparisons
                * df[df[NIM].isnull()].assign(_dummy_=1).groupby(groupby + ["_dummy_"], sort=False).ngroups,
            )
        else:
            if single_metric:
                if df[df[NIM].isnull()].shape[0] > 0:
                    number_success_metrics = 1
                else:
                    number_success_metrics = 0
            else:
                number_success_metrics = df[df[NIM].isnull()].groupby(metric_column, sort=False).ngroups

            number_segments = (
                1
                if len(segments) == 0 or not all(item in df.index.names for item in segments)
                else df.groupby(segments, sort=False).ngroups
            )

            return max(1, number_of_level_comparisons * max(1, number_success_metrics) * number_segments)
    else:
        raise ValueError(f"Unsupported correction method: {correction_method}.")


def add_adjusted_p_and_is_significant(df: DataFrame, **kwargs: Any) -> DataFrame:
    n_comparisons = kwargs[NUMBER_OF_COMPARISONS]
    if kwargs[FINAL_EXPECTED_SAMPLE_SIZE] is not None:
        if kwargs[CORRECTION_METHOD] not in [
            BONFERRONI,
            BONFERRONI_ONLY_COUNT_TWOSIDED,
            BONFERRONI_DO_NOT_COUNT_NON_INFERIORITY,
            SPOT_1,
        ]:
            raise ValueError(
                f"{kwargs[CORRECTION_METHOD]} not supported for sequential tests. Use one of"
                f"{BONFERRONI}, {BONFERRONI_ONLY_COUNT_TWOSIDED}, "
                f"{BONFERRONI_DO_NOT_COUNT_NON_INFERIORITY}, {SPOT_1}"
            )

        groups_except_ordinal = [
            column
            for column in df.index.names
            if kwargs[ORDINAL_GROUP_COLUMN] is not None
            and column is not None
            and (column != kwargs[ORDINAL_GROUP_COLUMN] or kwargs[FINAL_EXPECTED_SAMPLE_SIZE] is None)
        ]
        df = groupbyApply(
            df.groupby(groups_except_ordinal + [kwargs[METHOD], "level_1", "level_2"], as_index=False, sort=False),
            lambda df: compute_sequential_adjusted_alpha(df, **kwargs),
        )
    elif kwargs[CORRECTION_METHOD] in STEPWISE_AND_FDR_METHODS:
        if kwargs[CORRECTION_METHOD].startswith("spot-"):
            correction_method = kwargs[CORRECTION_METHOD][7:]
        else:
            correction_method = kwargs[CORRECTION_METHOD]
        df[ADJUSTED_ALPHA] = df[ALPHA] / n_comparisons
        is_significant, adjusted_p, _, _ = multipletests(
            pvals=df[P_VALUE], alpha=1 - kwargs[INTERVAL_SIZE], method=correction_method
        )
        df[ADJUSTED_P] = adjusted_p
        df[IS_SIGNIFICANT] = is_significant
    elif kwargs[CORRECTION_METHOD] in BONFERRONI_FAMILY_METHODS:
        df[ADJUSTED_ALPHA] = df[ALPHA] / n_comparisons
        df[ADJUSTED_P] = np.minimum(df[P_VALUE] * n_comparisons, 1)
        df[IS_SIGNIFICANT] = df[P_VALUE] < df[ADJUSTED_ALPHA]
    else:
        raise ValueError("Can't figure out which correction method to use :(")

    return df


def compute_sequential_adjusted_alpha(df: DataFrame, **kwargs: Any) -> DataFrame:
    if df[kwargs[METHOD]].isin([ZTEST, ZTESTLINREG]).all():
        adjusted_alpha = confidence_computers[ZTEST].compute_sequential_adjusted_alpha(df, **kwargs)
        df = df.merge(adjusted_alpha, left_index=True, right_index=True)
        df[IS_SIGNIFICANT] = df[P_VALUE] < df[ADJUSTED_ALPHA]
        df[P_VALUE] = None
        df[ADJUSTED_P] = None
        return df
    else:
        raise NotImplementedError("Sequential testing is only supported for z-test and z-testlinreg")


def add_ci(df: DataFrame, **kwargs: Any) -> DataFrame:
    method = df[kwargs[METHOD]].values[0]
    lower, upper = confidence_computers[method].ci(df, ALPHA, **kwargs)

    if kwargs[CORRECTION_METHOD] in BONFERRONI_FAMILY_METHODS:
        adjusted_lower, adjusted_upper = confidence_computers[method].ci(df, ADJUSTED_ALPHA, **kwargs)
    else:
        adjusted_lower, adjusted_upper = _coherent_adjusted_ci(df, **kwargs)

    return (
        df.assign(**{CI_LOWER: lower})
        .assign(**{CI_UPPER: upper})
        .assign(**{ADJUSTED_LOWER: adjusted_lower})
        .assign(**{ADJUSTED_UPPER: adjusted_upper})
    )


def _rowwise_adjusted_alpha(df: DataFrame) -> np.ndarray:
    """Per-hypothesis alpha whose test inversion matches the adjusted p-values.

    For a hypothesis with raw p-value ``p`` and adjusted p-value ``p_adj``,
    rejecting at family level ``alpha`` (``p_adj < alpha``) is equivalent to
    rejecting the raw test at level ``alpha_eff = alpha * p / p_adj``. Building
    the interval for each row at its own ``alpha_eff`` therefore makes the
    adjusted interval, the adjusted p-value and the significance flag agree on
    every row. Because every adjustment inflates p-values (``p_adj >= p``),
    ``alpha_eff <= alpha``, and with a single hypothesis ``p_adj == p`` so the
    interval reduces to the ordinary unadjusted one. The quantity only depends
    on the row's own p-values, so it is invariant to row ordering.
    """
    alpha = df[ALPHA].to_numpy(dtype=float)
    p_value = df[P_VALUE].to_numpy(dtype=float)
    adjusted_p = df[ADJUSTED_P].to_numpy(dtype=float)

    adjusted_alpha = np.divide(
        alpha * p_value,
        adjusted_p,
        out=np.full_like(alpha, np.nan),
        where=adjusted_p > 0,
    )
    # Adjusted p-values of exactly zero (floating point underflow on extremely
    # small p-values) make the ratio undefined. The Bonferroni per-comparison
    # level is always at least as small as any valid stepwise alpha_eff and
    # still rejects on these rows, so it is a safe finite fallback.
    underflow = ~np.isfinite(adjusted_alpha)
    if underflow.any():
        adjusted_alpha[underflow] = alpha[underflow] / max(len(df), 1)

    return np.minimum(adjusted_alpha, alpha)


def _coherent_adjusted_ci(df: DataFrame, **kwargs: Any):
    """Adjusted intervals coherent with the adjusted p-values.

    Stepwise (Holm, Hommel, Simes-Hochberg, ...) and FDR corrections do not
    correspond to a single shared per-row alpha. Instead each row is inverted
    at its own alpha from ``_rowwise_adjusted_alpha`` and non-significant rows
    are clipped so that their interval can never exclude the null hypothesis,
    guaranteeing consistency between intervals and significance calls.
    """
    method = df[kwargs[METHOD]].values[0]

    if method == BOOTSTRAP:
        # Bootstrap readouts carry no parametric p-values; keep the
        # percentile intervals at the shared Bonferroni-style adjusted alpha.
        return confidence_computers[method].ci(df, ADJUSTED_ALPHA, **kwargs)

    adjusted_alpha = _rowwise_adjusted_alpha(df)
    difference = df[DIFFERENCE].to_numpy(dtype=float)
    std_err = df[STD_ERR].to_numpy(dtype=float)
    null_hypothesis = df[NULL_HYPOTHESIS].to_numpy(dtype=float)
    preference = df[PREFERENCE_TEST].values[0]
    not_significant = ~df[IS_SIGNIFICANT].to_numpy(dtype=bool)

    if method == TTEST:
        degrees_of_freedom = confidence_computers[TTEST]._dof(df, **kwargs)

        def quantile(probability: np.ndarray) -> np.ndarray:
            return st.t.ppf(probability, degrees_of_freedom)
    else:
        # z-test, z-test-linreg and the (two-sided, normal) chi-squared test
        def quantile(probability: np.ndarray) -> np.ndarray:
            return st.norm.ppf(probability)

    if preference == TWO_SIDED:
        critical_value = quantile(1 - adjusted_alpha / 2)
        lower = difference - critical_value * std_err
        upper = difference + critical_value * std_err
        lower = np.where(not_significant, np.minimum(lower, null_hypothesis), lower)
        upper = np.where(not_significant, np.maximum(upper, null_hypothesis), upper)
    elif preference == "larger":
        critical_value = quantile(adjusted_alpha)
        lower = difference + critical_value * std_err
        upper = np.full_like(difference, np.inf)
        lower = np.where(not_significant, np.minimum(lower, null_hypothesis), lower)
    elif preference == "smaller":
        # statsmodels convention: upper = mean + ppf(1 - alpha) * std_err
        # (ppf(1 - alpha) is positive for the usual alpha values).
        critical_value = quantile(1 - adjusted_alpha)
        lower = np.full_like(difference, -np.inf)
        upper = difference + critical_value * std_err
        upper = np.where(not_significant, np.maximum(upper, null_hypothesis), upper)
    else:
        raise ValueError(f"Unknown test preference {preference}")

    index = df.index
    return Series(lower, index=index), Series(upper, index=index)


def set_alpha_and_adjust_preference(df: DataFrame, **kwargs: Any) -> DataFrame:
    alpha_0 = 1 - kwargs[INTERVAL_SIZE]
    if kwargs[CORRECTION_METHOD] == SPOT_1:
        alpha = np.where(df[PREFERENCE] != TWO_SIDED, 2 * alpha_0, alpha_0)
    else:
        alpha = alpha_0
    return df.assign(**{ALPHA: alpha}).assign(
        **{ADJUSTED_ALPHA_POWER_SAMPLE_SIZE: lambda df: df[ALPHA] / kwargs[NUMBER_OF_COMPARISONS]}
    )


def get_preference(df: DataFrame, correction_method: str):
    return TWO_SIDED if correction_method == SPOT_1 else df[PREFERENCE]


def add_adjusted_power(df: DataFrame, correction_method: str, metric_column: str, single_metric: bool) -> DataFrame:
    if correction_method in CORRECTION_METHODS_THAT_REQUIRE_METRIC_INFO:
        if metric_column is None:
            return df.assign(**{ADJUSTED_POWER: None})
        else:
            number_total_metrics = 1 if single_metric else df.groupby(metric_column, sort=False).ngroups
            if single_metric:
                if df[df[NIM].isnull()].shape[0] > 0:
                    number_success_metrics = 1
                else:
                    number_success_metrics = 0
            else:
                number_success_metrics = df[df[NIM].isnull()].groupby(metric_column, sort=False).ngroups

            number_guardrail_metrics = number_total_metrics - number_success_metrics
            power_correction = (
                number_guardrail_metrics if number_success_metrics == 0 else number_guardrail_metrics + 1
            )
            return df.assign(**{ADJUSTED_POWER: 1 - (1 - df[POWER]) / power_correction})
    else:
        return df.assign(**{ADJUSTED_POWER: df[POWER]})
