"""Per-user statistics with the numpy implementation, the way the nightly
report computes them: user ids are the group labels, so the labels are sparse
(a few thousand active users out of a million ids), and the output keeps one
slot per id.

    python tools/sparse_user_stats.py

Prints, for every statistic, the peak traced memory of the call next to the
size of the answer, the CPU time, and how far the answer of a few users is
from numpy applied to that user's rows alone.
"""

import sys
import time
import tracemalloc
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy_groupies as npg  # noqa: E402

rng = np.random.default_rng(2026)
n_ids = 1_000_000
users = rng.choice(n_ids, 2_000, replace=False)
uid = users[rng.integers(0, len(users), 30_000)]

latency_ms = rng.gamma(2.0, 40.0, uid.size)
latency_ms[rng.random(uid.size) < 0.05] = np.nan
# monotonically increasing hardware counter, read once per request
counter = (4_611_686_018_427_387_904 + np.cumsum(rng.integers(1, 9, uid.size))).astype(np.int64)

# last login of the request's session, missing for anonymous requests
last_login = np.datetime64("2026-01-01T00:00:00", "ns") + rng.integers(0, 10**15, uid.size).astype("timedelta64[ns]")
last_login[rng.random(uid.size) < 0.05] = np.datetime64("NaT", "ns")

columns = {"latency_ms": latency_ms, "counter": counter, "last_login": last_login}
calls = [
    ("latency_ms", "nanmean", {}),
    ("latency_ms", "nanvar", {"ddof": 1}),
    ("latency_ms", "nanstd", {"ddof": 1}),
    ("counter", "mean", {}),
    ("counter", "var", {"ddof": 1}),
    ("counter", "std", {"ddof": 1}),
    ("last_login", "nanmean", {}),
]


def per_user(values, func, ddof):
    if values.dtype.kind == "M":
        values = values[~np.isnat(values)].view(np.int64)
    if func.startswith("nan"):
        values = values[~np.isnan(values)]
        func = func[3:]
    if func == "mean":
        return np.mean(values)
    if values.dtype.kind == "i":
        values = values - values[0]
    return getattr(np, func)(values.astype(np.float64), ddof=ddof)


out_mb = n_ids * 8 / 2**20
print(f"{uid.size} rows, {len(users)} active users, ids up to {n_ids} -> answer {out_mb:.1f} MiB")
for col, func, kw in calls:
    a = columns[col]
    tracemalloc.start()
    t = time.process_time()
    res = npg.aggregate_np(uid, a, func=func, size=n_ids, **kw)
    cpu = time.process_time() - t
    peak = tracemalloc.get_traced_memory()[1] / 2**20
    tracemalloc.stop()
    worst = 0.0
    for u in users[:25]:
        want = per_user(a[uid == u], func, kw.get("ddof", 0))
        got = res.view(np.int64)[u] if res.dtype.kind == "M" else res[u]
        worst = max(worst, abs(float(got) - want) / max(abs(want), 1e-300))
    print(f"{col:>10} {func:>8}: peak {peak:7.1f} MiB ({peak / out_mb:4.1f}x answer)  cpu {cpu:6.2f}s  max rel. diff vs per-user numpy {worst:.2e}")
