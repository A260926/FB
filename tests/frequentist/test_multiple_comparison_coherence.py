"""Regression tests for coherent multiple-comparison adjusted intervals.

The adjusted confidence interval on every row must agree with that row's
adjusted p-value and significance flag: a row judged not significant may not
have an adjusted interval that excludes the null hypothesis. These tests pin
that guarantee for the stepwise and FDR corrections, together with row-order
invariance, the single-hypothesis special case and the performance budget for
highly segmented readouts.
"""
import time

import numpy as np
import pandas as pd
import pytest
from statsmodels.stats.multitest import multipletests

import spotify_confidence
from spotify_confidence.analysis.constants import (
    ADJUSTED_LOWER,
    ADJUSTED_P,
    ADJUSTED_UPPER,
    CI_LOWER,
    CI_UPPER,
    CORRECTION_METHODS,
    IS_SIGNIFICANT,
    P_VALUE,
    PREFERENCE_TEST,
    TWO_SIDED,
)

N_OBS = 1000
ALPHA = 0.05
# Treatment effects chosen so that Holm leaves some rows significant and some
# not at the 5% family level (standard error is sqrt(2 / 1000)).
EFFECTS = [0.02, 0.05, 0.10, 0.13, 0.16]


def _sumsq(n_obs, total, variance=1.0):
    # variance = (sumsq - total ** 2 / n) / (n - 1), solved for sumsq
    return (n_obs - 1) * variance + total ** 2 / n_obs


def _five_metric_frame(seed_order=None):
    rows = []
    for metric, effect in zip([f"metric_{i}" for i in range(len(EFFECTS))], EFFECTS):
        treatment_total = effect * N_OBS
        rows.append(
            {
                "metric": metric,
                "group": "control",
                "users": N_OBS,
                "value_sum": 0.0,
                "value_sumsq": _sumsq(N_OBS, 0.0),
            }
        )
        rows.append(
            {
                "metric": metric,
                "group": "treatment",
                "users": N_OBS,
                "value_sum": treatment_total,
                "value_sumsq": _sumsq(N_OBS, treatment_total),
            }
        )
    df = pd.DataFrame(rows)
    if seed_order is not None:
        df = df.sample(frac=1.0, random_state=seed_order).reset_index(drop=True)
    return df


def _holm_readout(df, correction_method="holm", absolute=True):
    test = spotify_confidence.ZTest(
        df,
        numerator_column="value_sum",
        numerator_sum_squares_column="value_sumsq",
        denominator_column="users",
        categorical_group_columns=["group", "metric"],
        metric_column="metric",
        treatment_column="group",
        interval_size=1 - ALPHA,
        correction_method=correction_method,
    )
    return test.multiple_difference(
        level="control",
        groupby="metric",
        level_as_reference=True,
        absolute=absolute,
        non_inferiority_margins=(None, "increase"),
    )


class TestAdjustedCICoherence:
    def test_every_row_interval_matches_significance(self):
        readout = _holm_readout(_five_metric_frame())

        # Adjusted p-values come straight from the same joint correction.
        _, expected_adjusted_p, _, _ = multipletests(readout[P_VALUE], alpha=ALPHA, method="holm")
        np.testing.assert_allclose(readout[ADJUSTED_P], expected_adjusted_p, rtol=1e-10)

        for _, row in readout.iterrows():
            if row[IS_SIGNIFICANT]:
                # One-sided "larger": a significant interval must lie above 0.
                assert row[ADJUSTED_LOWER] > 0
            else:
                # The reported contradiction: non-significant rows previously
                # had a positive adjusted lower bound. The null (0) must stay
                # inside the interval now.
                assert row[ADJUSTED_LOWER] <= 0
                assert np.isinf(row[ADJUSTED_UPPER])

    def test_known_holm_bounds(self):
        readout = _holm_readout(_five_metric_frame()).set_index("metric")
        # Values derived independently from the normal inversion of the Holm
        # adjusted p-values (see review notes in the change).
        np.testing.assert_almost_equal(readout.loc["metric_0", ADJUSTED_LOWER], -0.053560, 4)
        np.testing.assert_almost_equal(readout.loc["metric_1", ADJUSTED_LOWER], -0.037652, 4)
        np.testing.assert_almost_equal(readout.loc["metric_2", ADJUSTED_LOWER], 0.004831, 4)
        np.testing.assert_almost_equal(readout.loc["metric_3", ADJUSTED_LOWER], 0.029761, 4)
        np.testing.assert_almost_equal(readout.loc["metric_4", ADJUSTED_LOWER], 0.055963, 4)

        assert not readout.loc["metric_0", IS_SIGNIFICANT]
        assert not readout.loc["metric_1", IS_SIGNIFICANT]
        assert readout.loc["metric_2", IS_SIGNIFICANT]
        assert readout.loc["metric_3", IS_SIGNIFICANT]
        assert readout.loc["metric_4", IS_SIGNIFICANT]

    def test_adjusted_interval_is_not_wider_than_unadjusted(self):
        readout = _holm_readout(_five_metric_frame())
        # Every correction inflates p-values, so each row's effective alpha is
        # at most the unadjusted alpha: adjusted bounds are more conservative.
        assert np.all(readout[ADJUSTED_LOWER] <= readout[CI_LOWER])

    @pytest.mark.parametrize("seed_order", [1, 2, 3])
    def test_result_invariant_to_row_order(self, seed_order):
        reference = _holm_readout(_five_metric_frame()).sort_values("metric").reset_index(drop=True)
        shuffled = (
            _holm_readout(_five_metric_frame(seed_order=seed_order))
            .sort_values("metric")
            .reset_index(drop=True)
        )

        pd.testing.assert_frame_equal(
            reference[[P_VALUE, ADJUSTED_P, ADJUSTED_LOWER, ADJUSTED_UPPER, IS_SIGNIFICANT]],
            shuffled[[P_VALUE, ADJUSTED_P, ADJUSTED_LOWER, ADJUSTED_UPPER, IS_SIGNIFICANT]],
            check_dtype=False,
        )

    @pytest.mark.parametrize("correction_method", CORRECTION_METHODS)
    def test_single_hypothesis_matches_unadjusted_test(self, correction_method):
        single_metric = _five_metric_frame().query("metric == 'metric_2'")
        readout = _holm_readout(single_metric, correction_method=correction_method)
        assert len(readout) == 1
        # With one hypothesis there is nothing to correct for: the adjusted
        # interval equals the ordinary interval and the adjusted p-value the
        # raw p-value.
        np.testing.assert_allclose(readout[ADJUSTED_LOWER], readout[CI_LOWER], rtol=1e-10)
        np.testing.assert_allclose(readout[ADJUSTED_UPPER], readout[CI_UPPER], rtol=1e-10)
        np.testing.assert_allclose(readout[ADJUSTED_P], readout[P_VALUE], rtol=1e-10)

    def test_relative_lift_keeps_null_inside_for_non_significant_rows(self):
        # Non-zero baseline so the relative division is well defined.
        rows = []
        baseline = 2.0
        for metric, effect in zip([f"m{i}" for i in range(len(EFFECTS))], EFFECTS):
            control_total = baseline * N_OBS
            treatment_total = (baseline + effect) * N_OBS
            for group, total in (("control", control_total), ("treatment", treatment_total)):
                rows.append(
                    {
                        "metric": metric,
                        "group": group,
                        "users": N_OBS,
                        "value_sum": total,
                        "value_sumsq": _sumsq(N_OBS, total),
                    }
                )
        readout = _holm_readout(pd.DataFrame(rows), correction_method="simes-hochberg", absolute=False)
        for _, row in readout.iterrows():
            if not row[IS_SIGNIFICANT]:
                assert row[ADJUSTED_LOWER] <= 0
            else:
                assert row[ADJUSTED_LOWER] > 0

    def test_mixed_one_and_two_sided_never_contradicts(self):
        rows = []
        for metric, effect, direction in [
            ("up_metric", 0.16, "increase"),
            ("flat_metric", 0.02, None),
        ]:
            for group, total in (
                ("control", 0.0),
                ("treatment", effect * N_OBS),
            ):
                rows.append(
                    {
                        "metric": metric,
                        "group": group,
                        "users": N_OBS,
                        "value_sum": total,
                        "value_sumsq": _sumsq(N_OBS, total),
                        "preferred_direction": direction,
                        "non_inferiority_margin": None,
                    }
                )
        test = spotify_confidence.ZTest(
            pd.DataFrame(rows),
            numerator_column="value_sum",
            numerator_sum_squares_column="value_sumsq",
            denominator_column="users",
            categorical_group_columns=["group", "metric"],
            metric_column="metric",
            treatment_column="group",
            interval_size=1 - ALPHA,
            correction_method="holm",
        )
        readout = test.multiple_difference(
            level="control", groupby="metric", level_as_reference=True, non_inferiority_margins=True
        )
        for _, row in readout.iterrows():
            if not row[IS_SIGNIFICANT]:
                if row[PREFERENCE_TEST] == TWO_SIDED:
                    assert row[ADJUSTED_LOWER] <= 0 <= row[ADJUSTED_UPPER]
                else:
                    assert row[ADJUSTED_LOWER] <= 0


class TestSegmentedReadoutPerformance:
    def test_one_thousand_segments_readout_is_fast(self):
        rng = np.random.default_rng(0)
        segment_rows = []
        n_segments = 1000
        for i in range(n_segments):
            mu = float(10 ** rng.uniform(0.5, 2.0))
            for group in ("control", "treatment"):
                n = int(10 ** rng.uniform(3, 5))
                total = int(round(n * mu * rng.uniform(0.98, 1.02)))
                segment_rows.append(
                    (
                        f"c{i // 40:03d}",
                        f"p{i % 40:02d}",
                        group,
                        total,
                        _sumsq(n, total, variance=mu * mu),
                        n,
                    )
                )
        df = pd.DataFrame(
            segment_rows, columns=["country", "platform", "group", "value_sum", "value_sumsq", "users"]
        )
        test = spotify_confidence.ZTest(
            df,
            numerator_column="value_sum",
            numerator_sum_squares_column="value_sumsq",
            denominator_column="users",
            categorical_group_columns=["group", "country", "platform"],
        )
        start = time.process_time()
        readout = test.difference("control", "treatment", absolute=False, groupby=["country", "platform"])
        elapsed = time.process_time() - start

        assert len(readout) == n_segments
        # The previous implementation spent ~5.5s on ~600 segments (roughly 9ms
        # per segment) because it created two thread pools and fanned the work
        # out over single-row groups, on top of row-wise applies. The vectorized
        # path works the whole frame in a handful of numpy operations; the
        # ceiling below is a conservative regression guard well under the
        # requested 100x budget (~0.1s for this size at the old per-segment
        # cost), leaving room for slow and contended CI machines.
        assert elapsed < 0.5, f"segmented readout took {elapsed:.3f}s"
