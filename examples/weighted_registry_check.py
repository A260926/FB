"""登记库加权生存分析对账脚本。

用合成的登记库数据（延迟入组、倾向性得分权重、按人数汇总的频数权重）
跑一遍 Kaplan-Meier / Nelson-Aalen / 多组 log-rank，打印对账时关心的几个数。
"""
import resource
import sys
import time
import warnings

import numpy as np

warnings.simplefilter("ignore")
sys.path.insert(0, __file__.rsplit("/examples/", 1)[0])

from lifelines import KaplanMeierFitter, NelsonAalenFitter  # noqa: E402
from lifelines.statistics import multivariate_logrank_test  # noqa: E402


def registry(n, seed):
    rng = np.random.default_rng(seed)
    T = rng.weibull(1.3, n) * 10
    C = rng.uniform(0, 40, n)
    d = np.round(np.minimum(T, C), 3)
    e = (T <= C).astype(int)
    entry = np.round(rng.uniform(0, 1, n) * np.minimum(d, 3), 3)
    last = int(np.argmax(d))
    d[last] = np.round(d.max() + 1.0, 3)
    e[last] = 1  # 随访最久的那个人最后死亡
    w = rng.uniform(0.2, 3, n) * np.exp(rng.normal(0, 2, n))
    return d, e, entry, w


def rss_mib():
    r = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    return r / 2**20 if sys.platform == "darwin" else r / 1024


print("== 倾向性得分加权 + 延迟入组 ==")
for seed in (0, 2):
    d, e, entry, w = registry(300_000, seed)
    for unit, c in (("原始权重", 1.0), ("每千人", 1e-3)):
        km = KaplanMeierFitter().fit(d, e, entry=entry, weights=w * c)
        S = km.survival_function_.iloc[:, 0]
        v = km._cumulative_sq_.values * c  # Greenwood 方差，按权重换算倍数折回原单位
        mid = len(v) // 2
        print(
            f"数据集{seed} {unit:5s}: S(中位时间点)={S.iloc[mid]:.6f}  方差(折回原单位)={v[mid]:.6e}  "
            f"方差<0 或 NaN 的点={int((~(v >= 0)).sum())}  上界贴 1 的点={int((km.confidence_interval_.iloc[:, 1] >= 1).sum())}  "
            f"最后一人死亡后 S={S.iloc[-1]:.3g}"
        )
    na = NelsonAalenFitter(nelson_aalen_smoothing=False).fit(d, e, entry=entry, weights=w)
    H = na.cumulative_hazard_.iloc[:, 0].values
    print(f"数据集{seed} 累积风险最后一步增量={H[-1] - H[-2]:.10f}")

print("== Nelson-Aalen 默认配置 + 小数权重 ==")
d, e, entry, w = registry(20_000, 5)
try:
    NelsonAalenFitter().fit(d, e, entry=entry, weights=w)
    print("ok")
except Exception as ex:  # noqa: BLE001
    print(type(ex).__name__, str(ex)[:80])

print("== 汇总数据（频数权重） ==")
rng = np.random.default_rng(44)
n = 200_000
T = rng.weibull(1.3, n) * 10
C = rng.uniform(0, 25, n)
d = np.round(np.minimum(T, C), 2)
e = (T <= C).astype(int)
cnt = rng.integers(1, 400, n).astype(float)
before = rss_mib()
t0 = time.process_time()
NelsonAalenFitter().fit(d, e, weights=cnt)
print(f"{n} 行 总人数 {int(cnt.sum())}: 拟合 CPU {time.process_time() - t0:.2f}s  峰值 RSS 增量 {rss_mib() - before:.0f} MiB")

print("== 三组 log-rank（每万人换算的权重） ==")
g = rng.integers(0, 3, n)
w = rng.uniform(0.01, 1.0, n) * 1e4
try:
    r = multivariate_logrank_test(d, g, e, weights=w)
    print(f"statistic={r.test_statistic:.4f}")
except AssertionError as ex:
    print("AssertionError:", ex)
