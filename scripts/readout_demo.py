"""Weekly experiment readout on warehouse aggregates.

The warehouse export gives one row per (metric, segment, group) with integer
totals: users, sum of the metric and sum of squared metric. This script
rebuilds a small synthetic export with the same shape and prints the readout.
"""
import os
import sys
import time
import warnings

import numpy as np
import pandas as pd

warnings.filterwarnings("ignore")
sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import spotify_confidence as sc  # noqa: E402

pd.set_option("display.width", 200)
pd.set_option("display.max_columns", 20)


def totals(n, mean, sd):
    s = int(round(n * mean))
    return s, -(-(s * s + (n - 1) * n * int(round(sd * sd * 100)) // 100) // n), n


def metric_rows(spec, country="all"):
    rows = []
    for metric, (mean, sd, lift, direction) in spec.items():
        for g, f in (("control", 0.0), ("treatment", lift)):
            rows.append((metric, country, g, *totals(20_000, mean * (1 + f), sd), None, direction))
    return rows


def frame(rows):
    cols = ["metric", "country", "group", "value_sum", "value_sumsq", "users", "non_inferiority_margin",
            "preferred_direction"]
    return pd.DataFrame(rows, columns=cols).astype({"value_sum": "int64", "value_sumsq": "int64", "users": "int64"})


def corrected_readout(df, method, groupby, absolute=True):
    test = sc.ZTest(df, "value_sum", "value_sumsq", "users", categorical_group_columns=["group"] + groupby,
                    metric_column="metric", treatment_column="group", correction_method=method)
    out = test.difference("control", "treatment", groupby=groupby if len(groupby) > 1 else groupby[0],
                          absolute=absolute, non_inferiority_margins=True)
    cols = [c for c in groupby if c in out.columns] + [
        "difference", "p-value", "adjusted p-value", "is_significant", "ci_lower", "adjusted ci_lower"]
    return out[cols]


def main():
    spec = {
        "conversions": (4.0, 3.0, 0.035, "increase"),
        "minutes": (9.0, 8.0, 0.022, "increase"),
        "plays": (6.0, 5.5, 0.024, "increase"),
        "saves": (2.0, 1.9, 0.021, "increase"),
        "skips_avoided": (3.0, 2.0, 0.001, "increase"),
    }
    print("== success metrics, holm, one-sided")
    print(corrected_readout(frame(metric_rows(spec)), "holm", ["metric"]).round(6).to_string(index=False))

    print("== metric x country, simes-hochberg, relative lift")
    rows = []
    for country, la, lb in (("se", 0.03, 0.011), ("us", 0.022, 0.026), ("br", 0.004, 0.019)):
        rows += metric_rows({"conversions": (4.0, 3.2, la, "increase"), "minutes": (7.0, 6.5, lb, "increase")},
                            country)
    print(corrected_readout(frame(rows), "simes-hochberg", ["metric", "country"], absolute=False)
          .round(6).to_string(index=False))

    print("== country x platform breakdown")
    rng = np.random.default_rng(0)
    seg_rows = []
    for i in range(int(sys.argv[1]) if len(sys.argv) > 1 else 600):
        mu = float(10 ** rng.uniform(0.5, 2.0))
        for g in ("control", "treatment"):
            n = int(10 ** rng.uniform(3, 5))
            s = int(round(n * mu * rng.uniform(0.98, 1.02)))
            seg_rows.append((f"c{i // 40:03d}", f"p{i % 40:02d}", g, s, -(-(s * s + (n - 1) * n * int(mu * mu)) // n), n))
    df = pd.DataFrame(seg_rows, columns=["country", "platform", "group", "value_sum", "value_sumsq", "users"])
    test = sc.ZTest(df, "value_sum", "value_sumsq", "users", categorical_group_columns=["group", "country", "platform"])
    t0 = time.process_time()
    out = test.difference("control", "treatment", absolute=False, groupby=["country", "platform"])
    print(f"{len(out)} segments, {time.process_time() - t0:.2f} s CPU")


if __name__ == "__main__":
    main()
