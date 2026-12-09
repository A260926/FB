# -*- coding: utf-8 -*-
"""Regression tests for weighted non-parametric estimators.

These tests pin the behavior that motivated the weighted-estimator rework:

* multiplying every weight by a positive constant must not change the
  Kaplan-Meier curve or the (discrete) Nelson-Aalen cumulative hazard, and the
  variances must scale by the inverse of that constant;
* whether the terminal survival value collapses to zero must not depend on the
  weight scale, nor on floating-point round-off;
* fractional (propensity-style) weights, delayed entry, tied event times and
  data with no censoring must match high precision reference calculations;
* integer frequency weights must be equivalent to expanding each row into
  repeated unit-weight rows, including for the smoothed Nelson-Aalen estimator
  and the variance estimates;
* the default Nelson-Aalen configuration must accept fractional weights
  without raising and return finite, monotone estimates with non-negative
  variance that vary continuously with small weight perturbations;
* the multi-group log-rank test must work with arbitrarily scaled weights.
"""
import math

import numpy as np
import pandas as pd
import pytest
import numpy.testing as npt

from lifelines import KaplanMeierFitter, NelsonAalenFitter
from lifelines.statistics import multivariate_logrank_test, logrank_test
from lifelines.utils import survival_table_from_events


SCALES = (1.0, 0.01, 0.37, 1000.0, 12345.678)


@pytest.fixture
def weighted_dataset():
    rng = np.random.default_rng(20261210)
    n = 250
    durations = np.round(rng.exponential(scale=5.0, size=n), 3)
    entry = np.round(rng.uniform(0.0, 0.4, size=n) * durations, 3)
    events = (rng.random(n) < 0.82).astype(int)
    weights = rng.uniform(0.15, 27.0, size=n)
    return durations, events, entry, weights


def _relerr(a, b):
    a, b = np.asarray(a, dtype=float), np.asarray(b, dtype=float)
    denom = np.maximum(np.maximum(np.abs(a), np.abs(b)), 1e-300)
    return np.max(np.abs(a - b) / denom)


class TestWeightScaleInvariance:
    def test_km_curve_is_scale_invariant(self, weighted_dataset):
        durations, events, entry, weights = weighted_dataset
        base = KaplanMeierFitter().fit(durations, events, entry=entry, weights=weights)
        base_survival = base.survival_function_["KM_estimate"].to_numpy()
        for scale in SCALES[1:]:
            scaled = KaplanMeierFitter().fit(durations, events, entry=entry, weights=weights * scale)
            npt.assert_allclose(
                scaled.survival_function_["KM_estimate"].to_numpy(),
                base_survival,
                rtol=1e-9,
                atol=1e-12,
            )
            npt.assert_allclose(
                scaled.cumulative_density_.to_numpy(),
                base.cumulative_density_.to_numpy(),
                rtol=1e-9,
                atol=1e-12,
            )

    def test_km_variance_scales_inversely(self, weighted_dataset):
        durations, events, entry, weights = weighted_dataset
        base_var = KaplanMeierFitter().fit(durations, events, entry=entry, weights=weights)._cumulative_sq_.to_numpy()
        for scale in SCALES[1:]:
            scaled_var = KaplanMeierFitter().fit(
                durations, events, entry=entry, weights=weights * scale
            )._cumulative_sq_.to_numpy()
            nonzero = base_var > 0
            assert _relerr(base_var[nonzero], (scaled_var * scale)[nonzero]) < 1e-8
            npt.assert_array_equal(base_var == 0, scaled_var == 0)
            assert np.isfinite(scaled_var).all()
            assert (scaled_var >= 0).all()

    def test_na_discrete_curve_is_scale_invariant(self, weighted_dataset):
        durations, events, entry, weights = weighted_dataset
        base = NelsonAalenFitter(nelson_aalen_smoothing=False).fit(
            durations, events, entry=entry, weights=weights
        )
        base_hazard = base.cumulative_hazard_["NA_estimate"].to_numpy()
        for scale in SCALES[1:]:
            scaled = NelsonAalenFitter(nelson_aalen_smoothing=False).fit(
                durations, events, entry=entry, weights=weights * scale
            )
            npt.assert_allclose(
                scaled.cumulative_hazard_["NA_estimate"].to_numpy(), base_hazard, rtol=1e-9, atol=1e-12
            )
            base_var = base._cumulative_sq.to_numpy()
            scaled_var = scaled._cumulative_sq.to_numpy()
            nonzero = base_var > 0
            assert _relerr(base_var[nonzero], (scaled_var * scale)[nonzero]) < 1e-8

    def test_na_smooth_is_finite_monotone_and_non_negative_at_every_scale(self, weighted_dataset):
        durations, events, entry, weights = weighted_dataset
        for scale in SCALES:
            naf = NelsonAalenFitter(nelson_aalen_smoothing=True).fit(
                durations, events, entry=entry, weights=weights * scale
            )
            hazard = naf.cumulative_hazard_["NA_estimate"].to_numpy()
            variance = naf._cumulative_sq.to_numpy()
            assert np.isfinite(hazard).all()
            assert np.isfinite(variance).all()
            npt.assert_array_compare(np.greater_equal, np.diff(hazard), -1e-12)
            assert (variance >= 0).all()

    def test_terminal_zero_does_not_change_with_scale(self):
        # the final observed time exhausts the whole weighted risk set
        durations = np.array([1.0, 1.0, 2.0, 3.0, 3.0, 5.0])
        events = np.array([1, 1, 1, 0, 1, 1])
        weights = np.array([0.4, 1.6, 2.0, 0.7, 0.3, 1.0])
        terminal_values = set()
        for scale in SCALES:
            kmf = KaplanMeierFitter().fit(durations, events, weights=weights * scale)
            terminal_values.add(round(float(kmf.survival_function_["KM_estimate"].iloc[-1]), 12))
            naf = NelsonAalenFitter(nelson_aalen_smoothing=False).fit(durations, events, weights=weights * scale)
            assert np.isfinite(naf.cumulative_hazard_["NA_estimate"].to_numpy()).all()
        assert terminal_values == {0.0}

    def test_terminal_positive_survivor_does_not_change_with_scale(self):
        # a censored residual keeps the terminal survival strictly positive
        durations = np.array([1.0, 2.0, 3.0, 4.0])
        events = np.array([1, 1, 1, 0])
        weights = np.array([0.4, 1.6, 2.0, 0.5])
        terminal = []
        for scale in SCALES:
            kmf = KaplanMeierFitter().fit(durations, events, weights=weights * scale)
            terminal.append(float(kmf.survival_function_["KM_estimate"].iloc[-1]))
        assert all(v > 0 for v in terminal)
        assert _relerr(np.array(terminal), np.full_like(np.array(terminal), terminal[0])) < 1e-9


class TestReferenceSolutions:
    def test_no_censoring_km_matches_weighted_empirical_distribution(self, weighted_dataset):
        durations, _, _, weights = weighted_dataset
        events = np.ones_like(durations)
        kmf = KaplanMeierFitter().fit(durations, events, weights=weights)
        total_weight = weights.sum()
        for t, survival in kmf.survival_function_["KM_estimate"].items():
            empirical_cdf = weights[durations <= t].sum() / total_weight
            assert abs((1.0 - float(survival)) - empirical_cdf) < 1e-9

    def test_km_against_direct_reference(self, weighted_dataset):
        durations, events, entry, weights = weighted_dataset

        def reference(durations, events, entry, weights, scale):
            w = weights * scale
            times = np.unique(np.concatenate([durations, entry]))
            log_survival = 0.0
            greenwood = 0.0
            ref_s, ref_v = [], []
            balance = 0.0
            for i, t in enumerate(times):
                # first-period entrants are at risk before any deaths; later
                # entrants only join after their entrance time's events.
                if i == 0:
                    balance += w[entry == t].sum()
                population = balance
                deaths = w[(durations == t) & (events == 1)].sum()
                if population > 0 and deaths > 0:
                    remaining = population - deaths
                    if abs(remaining) <= 1e-12 * max(abs(population), abs(deaths)):
                        remaining = 0.0
                    log_survival += math.log(remaining) - math.log(population) if remaining > 0 else -math.inf
                    if remaining > 0:
                        greenwood += deaths / (population * remaining)
                ref_s.append(math.exp(log_survival))
                ref_v.append(greenwood)
                balance -= w[durations == t].sum()
                if i > 0:
                    balance += w[entry == t].sum()
            return np.array(ref_s), np.array(ref_v)

        for scale in (1.0, 1000.0, 0.013):
            ref_s, ref_v = reference(durations, events, entry, weights, scale)
            kmf = KaplanMeierFitter().fit(durations, events, entry=entry, weights=weights * scale)
            assert _relerr(kmf.survival_function_["KM_estimate"].to_numpy(), ref_s) < 1e-9
            got_v = kmf._cumulative_sq_.to_numpy()
            assert _relerr(got_v[ref_v > 0], ref_v[ref_v > 0]) < 1e-8

    def test_na_discrete_against_direct_reference(self, weighted_dataset):
        durations, events, entry, weights = weighted_dataset

        def reference(scale):
            w = weights * scale
            times = np.unique(np.concatenate([durations, entry]))
            cumulative_hazard = 0.0
            variance = 0.0
            ref_h, ref_v = [], []
            balance = 0.0
            for i, t in enumerate(times):
                if i == 0:
                    balance += w[entry == t].sum()
                population = balance
                deaths = w[(durations == t) & (events == 1)].sum()
                if population > 0 and deaths > 0:
                    remaining = population - deaths
                    if abs(remaining) <= 1e-12 * max(abs(population), abs(deaths)):
                        remaining = 0.0
                    jump = 1.0 if remaining == 0 else deaths / population
                    cumulative_hazard += jump
                    variance += deaths * remaining / population**3
                ref_h.append(cumulative_hazard)
                ref_v.append(variance)
                balance -= w[durations == t].sum()
                if i > 0:
                    balance += w[entry == t].sum()
            return np.array(ref_h), np.array(ref_v)

        for scale in (1.0, 1000.0, 0.013):
            ref_h, ref_v = reference(scale)
            naf = NelsonAalenFitter(nelson_aalen_smoothing=False).fit(
                durations, events, entry=entry, weights=weights * scale
            )
            assert _relerr(naf.cumulative_hazard_["NA_estimate"].to_numpy(), ref_h) < 1e-9
            got_v = naf._cumulative_sq.to_numpy()
            assert _relerr(got_v[ref_v > 0], ref_v[ref_v > 0]) < 1e-8

    def test_final_hazard_increment_is_exactly_one(self):
        durations = np.array([1.0, 2.0, 3.0])
        events = np.array([1, 1, 1])
        for scale in (1.0, 1000.0, 0.001):
            naf = NelsonAalenFitter(nelson_aalen_smoothing=False).fit(durations, events, weights=np.full(3, scale))
            increments = naf.cumulative_hazard_["NA_estimate"].diff().dropna().to_numpy()
            npt.assert_allclose(increments[-1], 1.0, rtol=0, atol=0)


class TestIntegerWeightsEquivalence:
    @pytest.mark.parametrize("smoothing", [True, False])
    def test_weighted_rows_equal_expanded_rows(self, smoothing):
        rng = np.random.default_rng(7)
        m = 40
        grouped_t = rng.integers(0, 12, size=m).astype(float)
        grouped_e = (rng.random(m) < 0.85).astype(int)
        grouped_w = rng.integers(1, 6, size=m)

        expanded_t = np.repeat(grouped_t, grouped_w)
        expanded_e = np.repeat(grouped_e, grouped_w)

        weighted = NelsonAalenFitter(nelson_aalen_smoothing=smoothing).fit(
            grouped_t, grouped_e, weights=grouped_w.astype(float)
        )
        expanded = NelsonAalenFitter(nelson_aalen_smoothing=smoothing).fit(expanded_t, expanded_e)
        npt.assert_allclose(
            weighted.cumulative_hazard_.to_numpy(),
            expanded.cumulative_hazard_.to_numpy(),
            rtol=1e-12,
            atol=1e-12,
        )
        npt.assert_allclose(
            weighted._cumulative_sq.to_numpy(),
            expanded._cumulative_sq.to_numpy(),
            rtol=1e-12,
            atol=1e-12,
        )

    def test_km_weighted_rows_equal_expanded_rows(self):
        rng = np.random.default_rng(11)
        m = 40
        grouped_t = rng.integers(0, 12, size=m).astype(float)
        grouped_e = (rng.random(m) < 0.85).astype(int)
        grouped_w = rng.integers(1, 6, size=m)

        expanded_t = np.repeat(grouped_t, grouped_w)
        expanded_e = np.repeat(grouped_e, grouped_w)

        weighted = KaplanMeierFitter().fit(grouped_t, grouped_e, weights=grouped_w.astype(float))
        expanded = KaplanMeierFitter().fit(expanded_t, expanded_e)
        npt.assert_allclose(
            weighted.survival_function_.to_numpy(),
            expanded.survival_function_.to_numpy(),
            rtol=1e-12,
            atol=1e-12,
        )
        npt.assert_allclose(
            weighted._cumulative_sq_.to_numpy(),
            expanded._cumulative_sq_.to_numpy(),
            rtol=1e-12,
            atol=1e-12,
        )


class TestFractionalWeightsRobustness:
    def test_default_na_accepts_fractional_weights(self, weighted_dataset):
        durations, events, entry, weights = weighted_dataset
        # the default configuration used to raise IndexError on float weights
        naf = NelsonAalenFitter()
        naf.fit(durations, events, entry=entry, weights=weights)
        hazard = naf.cumulative_hazard_["NA_estimate"].to_numpy()
        variance = naf._cumulative_sq.to_numpy()
        assert np.isfinite(hazard).all()
        assert np.isfinite(variance).all()
        npt.assert_array_compare(np.greater_equal, np.diff(hazard), -1e-12)
        assert (variance >= 0).all()

    def test_estimates_change_continuously_under_weight_perturbation(self, weighted_dataset):
        durations, events, entry, weights = weighted_dataset
        rng = np.random.default_rng(99)
        base_km = KaplanMeierFitter().fit(durations, events, entry=entry, weights=weights).survival_function_.to_numpy()
        perturbed_weights = weights * (1.0 + 1e-9 * rng.standard_normal(weights.size))
        new_km = KaplanMeierFitter().fit(
            durations, events, entry=entry, weights=perturbed_weights
        ).survival_function_.to_numpy()
        assert np.max(np.abs(new_km - base_km)) < 1e-6

        base_na = NelsonAalenFitter().fit(durations, events, entry=entry, weights=weights).cumulative_hazard_.to_numpy()
        new_na = NelsonAalenFitter().fit(
            durations, events, entry=entry, weights=perturbed_weights
        ).cumulative_hazard_.to_numpy()
        assert np.max(np.abs(new_na - base_na)) < 1e-6

    def test_km_variance_is_never_negative_or_nan(self, weighted_dataset):
        durations, events, entry, weights = weighted_dataset
        for scale in (0.001, 1.0, 1000.0):
            kmf = KaplanMeierFitter().fit(durations, events, entry=entry, weights=weights * scale)
            variance = kmf._cumulative_sq_.to_numpy()
            assert np.isfinite(variance).all()
            assert (variance >= 0).all()
            ci = kmf.confidence_interval_.to_numpy()
            assert np.isfinite(ci).all()


class TestEventTable:
    def test_table_matches_naive_groupby_reference(self):
        rng = np.random.default_rng(3)
        for fractional in (True, False):
            n = 200
            durations = rng.integers(-2, 15, size=n)
            entry = rng.integers(-2, 10, size=n)
            entry = np.minimum(entry, durations)
            events = (rng.random(n) < 0.8).astype(int)
            if fractional:
                weights = rng.uniform(0.2, 8.0, size=n)
            else:
                weights = rng.integers(1, 5, size=n).astype(float)
            table = survival_table_from_events(durations, events, entry, weights=weights)

            df = pd.DataFrame({"t": durations, "w": weights, "e": events, "b": entry})
            removed = df.groupby("t")["w"].sum()
            observed = df[df["e"] == 1].groupby("t")["w"].sum()
            births = df.groupby("b")["w"].sum()
            for t, row in table.iterrows():
                assert abs(row["removed"] - removed.get(t, 0.0)) < 1e-9
                assert abs(row["observed"] - observed.get(t, 0.0)) < 1e-9
                assert abs(row["entrance"] - births.get(t, 0.0)) < 1e-9
                assert abs(row["censored"] - (row["removed"] - row["observed"])) < 1e-9

    def test_integral_float_weights_keep_integer_table(self):
        table = survival_table_from_events(
            np.array([1, 1, 2, 3]), np.array([1, 0, 1, 1]), weights=np.array([2.0, 3.0, 1.0, 4.0])
        )
        assert np.issubdtype(table["removed"].dtype, np.integer)
        assert table["removed"].sum() == 10


def _reference_logrank(durations, groups, events, weights):
    """Independent, dictionary-based reference for the (unweighted) log-rank test.

    Computes the same quantities as lifelines: per-time group at-risk counts,
    observed-minus-expected scores, and the covariance of the first ``g-1``
    groups contrasted against the final group.
    """
    unique_groups = np.unique(groups)
    g = unique_groups.size
    event_times = np.unique(durations[events == 1])
    z = np.zeros(g)
    covariance = np.zeros((g - 1, g - 1))
    for t in event_times:
        at_risk = {grp: float(weights[(groups == grp) & (durations >= t)].sum()) for grp in unique_groups}
        deaths = {
            grp: float(weights[(groups == grp) & (durations == t) & (events == 1)].sum()) for grp in unique_groups
        }
        n_total = sum(at_risk.values())
        d_total = sum(deaths.values())
        for j, grp in enumerate(unique_groups):
            z[j] += deaths[grp] - at_risk[grp] * d_total / n_total
        # mirror lifelines' exact factor, including the n_total == 1 edge case
        # where (n-d)/(n-1) is undefined and is replaced by 1.
        ratio = 1.0 if n_total == 1 else (n_total - d_total) / (n_total - 1)
        factor = ratio * d_total / n_total**2
        for j in range(g - 1):
            for k in range(g - 1):
                n_j, n_k = at_risk[unique_groups[j]], at_risk[unique_groups[k]]
                if j == k:
                    covariance[j, j] += factor * n_j * (n_total - n_j)
                else:
                    covariance[j, k] -= factor * n_j * n_k
    z_contrast = z[:-1]
    return float(z_contrast @ np.linalg.pinv(covariance) @ z_contrast)


class TestWeightedLogrank:
    @pytest.fixture
    def three_group_data(self):
        rng = np.random.default_rng(31337)
        n = 300
        durations = rng.exponential(scale=5.0, size=n)
        groups = rng.integers(0, 3, size=n)
        events = (rng.random(n) < 0.85).astype(int)
        weights = rng.uniform(0.3, 25.0, size=n)
        return durations, groups, events, weights

    def test_three_groups_large_weights_match_reference(self, three_group_data):
        durations, groups, events, weights = three_group_data
        # the reference and lifelines implement the same hypergeometric formula,
        # so they agree closely at any weight scale; the large scale is the one
        # that used to raise "Sum is not zero."
        for scale in (1.0, 1e4):
            reference_statistic = _reference_logrank(durations, groups, events, weights * scale)
            result = multivariate_logrank_test(durations, groups, events, weights=weights * scale)
            assert math.isfinite(result.test_statistic)
            assert abs(result.test_statistic - reference_statistic) / max(abs(reference_statistic), 1e-12) < 1e-8

    def test_logrank_does_not_raise_on_per_ten_thousand_weights(self, three_group_data):
        durations, groups, events, weights = three_group_data
        # this used to trip the hard "Sum is not zero." assertion
        result = multivariate_logrank_test(durations, groups, events, weights=weights * 1e4)
        assert math.isfinite(result.test_statistic)
        assert math.isfinite(result.p_value)

    def test_integer_weights_equal_expanded_rows_for_logrank(self):
        rng = np.random.default_rng(55)
        n = 120
        durations = rng.integers(1, 20, size=n).astype(float)
        groups = rng.integers(0, 2, size=n)
        events = (rng.random(n) < 0.8).astype(int)
        freq = rng.integers(1, 5, size=n)

        expanded_t = np.repeat(durations, freq)
        expanded_g = np.repeat(groups, freq)
        expanded_e = np.repeat(events, freq)

        weighted_result = multivariate_logrank_test(durations, groups, events, weights=freq.astype(float))
        expanded_result = multivariate_logrank_test(expanded_t, expanded_g, expanded_e)
        npt.assert_allclose(weighted_result.test_statistic, expanded_result.test_statistic, rtol=1e-10)
        npt.assert_allclose(weighted_result.p_value, expanded_result.p_value, rtol=1e-10)

    def test_two_group_logrank_finite_at_every_scale(self, three_group_data):
        durations, groups, events, weights = three_group_data
        mask = groups < 2
        for scale in (0.01, 1.0, 1000.0):
            result = logrank_test(
                durations[mask & (groups == 0)],
                durations[mask & (groups == 1)],
                events[mask & (groups == 0)],
                events[mask & (groups == 1)],
                weights_A=weights[mask & (groups == 0)] * scale,
                weights_B=weights[mask & (groups == 1)] * scale,
            )
            assert math.isfinite(result.test_statistic)
            assert math.isfinite(result.p_value)

    @pytest.mark.parametrize("weightings", ["wilcoxon", "tarone-ware", "peto"])
    def test_weighted_logrank_variants_accept_scaled_weights(self, three_group_data, weightings):
        durations, groups, events, weights = three_group_data
        result = multivariate_logrank_test(
            durations, groups, events, weights=weights * 999.0, weightings=weightings
        )
        assert math.isfinite(result.test_statistic)


class TestLargeData:
    def test_aggregate_data_na_fit_peak_memory_is_bounded(self):
        # registry-style summary data: ~200k rows, ~40 million total subjects.
        rng = np.random.default_rng(2026)
        rows = 200_000
        durations = rng.integers(1, rows, size=rows)
        events = (rng.random(rows) < 0.9).astype(int)
        weights = rng.integers(50, 400, size=rows).astype(float)
        assert weights.sum() > 3e7

        resource = pytest.importorskip("resource")
        import sys

        before = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
        # macOS reports bytes, Linux reports kilobytes
        if sys.platform != "darwin":
            before *= 1024

        naf = NelsonAalenFitter(nelson_aalen_smoothing=False).fit(durations, events, weights=weights)

        after = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
        if sys.platform != "darwin":
            after *= 1024

        assert after - before < 64 * 1024 * 1024
        assert np.isfinite(naf.cumulative_hazard_.to_numpy()).all()
        assert (naf._cumulative_sq.to_numpy() >= 0).all()

    def test_million_row_delayed_entry_fractional_weights(self):
        # exercises the continuous-time sort path with late entry and weights
        rng = np.random.default_rng(424)
        n = 1_000_000
        durations = rng.exponential(scale=10.0, size=n)
        entry = rng.uniform(0.0, 1.0, size=n) * durations
        events = (rng.random(n) < 0.8).astype(int)
        weights = rng.uniform(0.2, 12.0, size=n)

        kmf = KaplanMeierFitter().fit(durations, events, entry=entry, weights=weights)
        naf = NelsonAalenFitter(nelson_aalen_smoothing=False).fit(
            durations, events, entry=entry, weights=weights
        )

        assert np.isfinite(kmf.survival_function_.to_numpy()).all()
        assert np.isfinite(naf.cumulative_hazard_.to_numpy()).all()
        assert (kmf._cumulative_sq_.to_numpy() >= 0).all()
        assert (naf._cumulative_sq.to_numpy() >= 0).all()

        # same fits under a global weight rescale must give identical curves
        scale = 137.0
        kmf_scaled = KaplanMeierFitter().fit(durations, events, entry=entry, weights=weights * scale)
        naf_scaled = NelsonAalenFitter(nelson_aalen_smoothing=False).fit(
            durations, events, entry=entry, weights=weights * scale
        )
        npt.assert_allclose(
            kmf_scaled.survival_function_.to_numpy(),
            kmf.survival_function_.to_numpy(),
            rtol=1e-9,
            atol=1e-12,
        )
        npt.assert_allclose(
            naf_scaled.cumulative_hazard_.to_numpy(),
            naf.cumulative_hazard_.to_numpy(),
            rtol=1e-9,
            atol=1e-12,
        )
