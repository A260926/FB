"""Nightly repeated-measures report used by the experiment platform.

Runs the one-way repeated measures ANOVA and the mixed (between x within) ANOVA on a few
synthetic panels that mimic what the analysts send us, and prints the numbers they look at.

    python examples/repeated_measures_report.py [--quick]
"""

import sys
import time
import warnings

import numpy as np
import pandas as pd

import pingouin as pg

warnings.filterwarnings("ignore")
QUICK = "--quick" in sys.argv


def panel(rng, n_per_group, profiles, sd=(1.0, 1.0, 1.5, 2.0), baseline_sd=1.0):
    """Long-format panel: one row per subject x time point."""
    rows = []
    sid = 0
    k = len(sd)
    for g, prof in profiles.items():
        for _ in range(n_per_group):
            base = rng.normal(0, baseline_sd)
            noise = rng.normal(0, sd)
            for t in range(k):
                rows.append((f"u{sid:06d}", g, f"T{t}", base + prof[t] + noise[t]))
            sid += 1
    return pd.DataFrame(rows, columns=["user", "arm", "week", "score"])


def show(title, df):
    print(f"\n== {title}")
    print(df.round(5).to_string(index=False))


rng = np.random.default_rng(20261209)

# 1) Same within-group noise, group profiles drifting apart.
base = panel(rng, 25, {"ctrl": [0, 0, 0, 0], "treat": [0, 0, 0, 0]})
shape = np.array([-1.5, -0.5, 0.5, 1.5])
for scale in [0.0, 1.0, 3.0]:
    df = base.copy()
    t = df["week"].str[1].astype(int).to_numpy()
    sign = np.where(df["arm"] == "ctrl", 1.0, -1.0)
    df["score"] += scale * sign * shape[t]
    aov = pg.mixed_anova(df, dv="score", within="week", between="arm", subject="user",
                         correction=True)
    show(f"mixed design, profile separation x{scale}", aov)

# 2) Subjects with very different baselines (raw counters, absolute timestamps...)
df = panel(rng, 20, {"ctrl": [0, 0.3, 0.6, 0.9], "treat": [0, 0.6, 0.0, 0.9]})
offsets = rng.normal(size=df["user"].nunique())
codes = pd.factorize(df["user"])[0]
for mag in [0.0, 1e4, 1e6, 1e8]:
    d2 = df.copy()
    d2["score"] += mag * offsets[codes]
    rm = pg.rm_anova(d2, dv="score", within="week", subject="user", correction=True)
    mx = pg.mixed_anova(d2, dv="score", within="week", between="arm", subject="user")
    print(f"baseline spread {mag:>8.0e}: one-way F={rm.at[0, 'F']:.6f} eps={rm.at[0, 'eps']:.6f}"
          f" | mixed F(week)={mx.at[1, 'F']:.6f} F(inter)={mx.at[2, 'F']:.6f}")

# 3) Null simulation: no week effect, opposite group profiles, unequal variances.
n_sim = 60 if QUICK else 200
rej = 0
for _ in range(n_sim):
    df = panel(rng, 12, {"ctrl": shape, "treat": -shape}, sd=(0.5, 1.0, 2.0, 3.0))
    aov = pg.mixed_anova(df, dv="score", within="week", between="arm", subject="user",
                         correction=True)
    rej += aov.at[1, "p_GG_corr"] < 0.05
print(f"\nnull simulation: week effect rejected in {rej}/{n_sim} runs at alpha=0.05")

# 4) Production-size panel, as exported from the warehouse (integer user ids, categorical
#    week / arm columns).
n = 20_000 if QUICK else 100_000
k = 6
ids = rng.choice(np.arange(10**9, 10**9 + 50 * n), size=n, replace=False)
subj = np.repeat(np.arange(n), k)
week = np.tile(np.arange(k), n)
big = pd.DataFrame({
    "user": ids[subj],
    "arm": pd.Categorical.from_codes(subj % 3, ["a", "b", "c"]),
    "week": pd.Categorical.from_codes(week, [f"W{w}" for w in range(k)]),
    "score": rng.normal(size=n)[subj] + 0.01 * week + rng.normal(size=n * k),
}).sample(frac=1.0, random_state=0)
for name, fn in [
    ("one-way", lambda: pg.rm_anova(big, dv="score", within="week", subject="user")),
    ("mixed", lambda: pg.mixed_anova(big, dv="score", within="week", between="arm",
                                     subject="user")),
]:
    t0 = time.process_time()
    fn()
    print(f"{name} on {len(big)} rows: {time.process_time() - t0:.3f} s CPU")
