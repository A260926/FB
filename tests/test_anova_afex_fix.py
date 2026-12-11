"""Regression tests for the afex/SPSS-compatible mixed-design ANOVA fix.

These tests pin the Greenhouse-Geisser / Mauchly quantities of
:func:`pingouin.mixed_anova` to the R ``afex`` / SPSS convention (pooled
within-group contrast covariance) and check the transformation invariance and
performance-sensitive vectorized core described in the task brief.

The numerical anchors were obtained from the repository datasets and match
R afex to the reported precision (e.g. ``mixed_anova.csv``: afex eps ~= 0.998,
GG p for Time ~= 0.0204 and Interaction ~= 0.0697;
``mixed_anova_unbalanced.csv``: Mauchly p ~= 0.754).
"""

import numpy as np
import pandas as pd
import pytest
from numpy.testing import assert_allclose

from pingouin import read_dataset
from pingouin.parametric import mixed_anova, rm_anova

DF_MIXED = read_dataset("mixed_anova.csv")
DF_UNBAL = read_dataset("mixed_anova_unbalanced.csv")
DF_WIDE = read_dataset("rm_anova_wide")


# ---------------------------------------------------------------------------
# Exact afex / SPSS anchors on the shipped datasets
# ---------------------------------------------------------------------------

def test_mixed_anova_balanced_afex_correction():
    """Balanced 2 groups x 3 times: pooled GG eps ~= 0.99812 for both rows."""
    aov = mixed_anova(
        data=DF_MIXED, dv="Scores", within="Time", subject="Subject",
        between="Group", correction=True,
    )
    # Both within-subject rows must report the shared correction factor and
    # corrected p-value (the interaction row used to miss p_GG_corr).
    assert aov.at[1, "Source"] == "Time"
    assert aov.at[2, "Source"] == "Interaction"
    assert not np.isnan(aov.at[1, "p_GG_corr"])
    assert not np.isnan(aov.at[2, "p_GG_corr"])

    assert_allclose(aov.at[1, "eps"], 0.99812027, rtol=1e-6)
    assert_allclose(aov.at[2, "eps"], 0.99812027, rtol=1e-6)
    assert_allclose(aov.at[1, "W_spher"], 0.99811673, rtol=1e-6)
    assert_allclose(aov.at[2, "W_spher"], 0.99811673, rtol=1e-6)
    assert_allclose(aov.at[1, "p_spher"], 0.94769384, rtol=1e-6)
    assert_allclose(aov.at[2, "p_spher"], 0.94769384, rtol=1e-6)

    # afex-reported corrected p-values (prompt anchors: 0.0204 / 0.0697).
    assert_allclose(aov.at[1, "p_GG_corr"], 0.02043766, rtol=1e-6)
    assert_allclose(aov.at[2, "p_GG_corr"], 0.06965503, rtol=1e-6)

    # Uncorrected table stays identical to the previously validated values.
    assert_allclose(aov.loc[:, "F"], [5.05170879, 4.02739419, 2.72799559],
                    rtol=1e-6)
    assert_allclose(aov.loc[:, "p_unc"], [0.02841978, 0.02036941, 0.06954481],
                    rtol=1e-6)
    assert_allclose(aov.loc[:, "np2"], [0.08012009, 0.06492928, 0.04492155],
                    rtol=1e-6)
    assert list(aov["DF1"]) == [1, 2, 2]
    assert list(aov["DF2"]) == [58, 116, 116]


def test_mixed_anova_unbalanced_afex_sphericity():
    """Unbalanced 3 groups x 4 times: Mauchly p ~= 0.754 (afex)."""
    aov = mixed_anova(
        data=DF_UNBAL, dv="Scores", within="Time", subject="Subject",
        between="Group", correction=True,
    )
    assert_allclose(aov.at[1, "eps"], 0.92537397, rtol=1e-6)
    assert_allclose(aov.at[2, "eps"], 0.92537397, rtol=1e-6)
    assert_allclose(aov.at[1, "W_spher"], 0.88503178, rtol=1e-6)
    assert_allclose(aov.at[1, "p_spher"], 0.75352378, rtol=1e-6)
    # Prompt anchor: afex Mauchly p = 0.754 (old pooled-raw path gave 0.740).
    assert round(aov.at[1, "p_spher"], 3) == 0.754
    assert_allclose(aov.at[1, "p_GG_corr"], 0.17792049, rtol=1e-6)
    assert_allclose(aov.at[2, "p_GG_corr"], 0.50308029, rtol=1e-6)
    # Locked uncorrected values from the existing test suite.
    assert_allclose(aov.loc[:, "F"], [2.30264156, 1.70705941, 0.88771984],
                    rtol=1e-6)


def test_rm_anova_one_way_unchanged_afex_values():
    """The one-way repeated-measures path must keep matching its anchors."""
    aov = rm_anova(data=DF_WIDE, detailed=True, correction=True)
    assert_allclose(aov.at[0, "F"], 5.20065155, rtol=1e-6)
    assert_allclose(aov.at[0, "eps"], 0.69432933, rtol=1e-6)
    assert_allclose(aov.at[0, "W_spher"], 0.30678373, rtol=1e-6)
    assert_allclose(aov.at[0, "p_GG_corr"], 0.01669930, rtol=1e-6)


def test_auto_correction_uses_pooled_decision():
    """Default 'auto' must expose the same corrected columns when Mauchly
    rejects sphericity (heteroscedastic crossover panel)."""
    rng = np.random.default_rng(7)
    # Strongly heteroscedastic across time points -> Mauchly rejects by a wide
    # margin for this sample size, so 'auto' switches on the GG correction.
    df = _crossover_panel(rng, n_per_group=12, k=4, sd=(0.3, 1.0, 2.5, 4.0))
    aov = mixed_anova(df, dv="score", within="week", subject="user",
                      between="arm")
    # This design is strongly non-spherical: auto should have switched on the
    # correction and both within rows should carry p_GG_corr.
    assert "p_GG_corr" in aov.columns
    assert not np.isnan(aov.at[1, "p_GG_corr"])
    assert not np.isnan(aov.at[2, "p_GG_corr"])


# ---------------------------------------------------------------------------
# Transformation invariance of the within-subject rows
# ---------------------------------------------------------------------------

def _crossover_panel(rng, n_per_group=15, k=6, sd=None):
    shape = np.linspace(-1.5, 1.5, k)
    if sd is None:
        sd = np.linspace(0.8, 1.6, k)
    else:
        sd = np.asarray(sd, dtype=float)
    rows = []
    sid = 0
    for arm, profile in {"ctrl": shape, "treat": -shape}.items():
        for _ in range(n_per_group):
            base = rng.normal(0.0, 1.0)
            noise = rng.normal(0.0, sd)
            for t in range(k):
                rows.append((f"u{sid:06d}", arm, f"T{t}",
                             base + profile[t] + noise[t]))
            sid += 1
    return pd.DataFrame(rows, columns=["user", "arm", "week", "score"])


WITHIN_COLS = ["F", "p_unc", "eps", "W_spher", "p_spher", "p_GG_corr", "np2"]


def _within_signature(aov):
    return aov.loc[[1, 2], WITHIN_COLS].to_numpy(dtype=float)


@pytest.fixture(scope="module")
def base_panel_result():
    rng = np.random.default_rng(20261209)
    df = _crossover_panel(rng)
    return df, mixed_anova(df, dv="score", within="week", subject="user",
                          between="arm", correction=True)


def _assert_invariant(df_variant, base_result, **kwargs):
    aov = mixed_anova(
        df_variant, dv="score", within=kwargs.pop("within", "week"),
        subject=kwargs.pop("subject", "user"), between=kwargs.pop("between", "arm"),
        correction=True, **kwargs,
    )
    assert_allclose(_within_signature(aov), _within_signature(base_result),
                    rtol=1e-7, atol=1e-12)


def test_invariance_affine_scale_negate_constant(base_panel_result):
    df, base = base_panel_result
    df2 = df.copy()
    df2["score"] = -3.7 * df2["score"] + 123.456
    _assert_invariant(df2, base)


def test_invariance_subject_wise_constant_shifts(base_panel_result):
    df, base = base_panel_result
    rng = np.random.default_rng(11)
    offsets = rng.normal(0.0, 1e3, size=df["user"].nunique())
    codes = pd.factorize(df["user"])[0]
    df2 = df.copy()
    df2["score"] = df2["score"] + offsets[codes]
    aov = mixed_anova(df2, dv="score", within="week", subject="user",
                      between="arm", correction=True)
    assert_allclose(_within_signature(aov), _within_signature(base),
                    rtol=1e-6, atol=1e-8)


def test_invariance_row_shuffle(base_panel_result):
    df, base = base_panel_result
    df2 = df.sample(frac=1.0, random_state=0).reset_index(drop=True)
    _assert_invariant(df2, base)


def test_invariance_subject_id_remap(base_panel_result):
    df, base = base_panel_result
    mapping = {u: f"participant-{i:05d}" for i, u in enumerate(df["user"].unique())}
    df2 = df.rename(columns={"user": "user_id"})
    df2["user_id"] = df2["user_id"].map(mapping)
    _assert_invariant(df2, base, subject="user_id")


def test_invariance_level_renaming(base_panel_result):
    df, base = base_panel_result
    df2 = df.rename(columns={"arm": "group", "week": "time"})
    df2["group"] = df2["group"].map({"ctrl": "A", "treat": "B"})
    df2["time"] = df2["time"].map({f"T{t}": f"week_{t}" for t in range(6)})
    aov = mixed_anova(df2, dv="score", within="time", subject="user",
                      between="group", correction=True)
    assert_allclose(_within_signature(aov), _within_signature(base),
                    rtol=1e-7, atol=1e-12)


def test_invariance_condition_category_order(base_panel_result):
    df, base = base_panel_result
    levels = list(reversed(sorted(df["week"].unique())))
    df2 = df.copy()
    df2["week"] = pd.Categorical(df2["week"], categories=levels, ordered=False)
    df2 = df2.sample(frac=1.0, random_state=3).reset_index(drop=True)
    _assert_invariant(df2, base)


def test_overlapping_subject_ids_still_raise():
    rng = np.random.default_rng(0)
    df = _crossover_panel(rng, n_per_group=4, k=3)
    # Assign the same subject ids (0..3) to the subjects of both groups so that
    # each (subject, time) cell maps to two between-subject groups.
    df["user"] = df.groupby("arm", group_keys=False).cumcount() // 3
    with pytest.raises(ValueError, match="Subject IDs cannot overlap"):
        mixed_anova(df, dv="score", within="week", subject="user",
                    between="arm", correction=True)
