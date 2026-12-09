"""
Spike frames vs. implementation="scaling"
=========================================

Small reproduction used by the batch-scoring job: the same models are scored
with ``implementation="scaling"`` and ``implementation="log"`` on data that
contains a few corrupted sensor frames, and the CPU time of both paths is
printed for a clean batch.
"""
import time
import warnings

import numpy as np

from hmmlearn import hmm

warnings.simplefilter("ignore")
rng = np.random.default_rng(7)


def gaussian_model(impl, n, d, transmat, startprob, means, **kw):
    m = hmm.GaussianHMM(n, covariance_type="diag", init_params="",
                        implementation=impl, **kw)
    m.startprob_, m.transmat_, m.means_ = startprob, transmat, means
    m.covars_ = np.ones((n, d))
    return m


def report(label, fn):
    try:
        val = fn()
    except Exception as exc:  # noqa: BLE001
        print(f"  {label:<34} {type(exc).__name__}: {exc}")
        return
    if np.ndim(val) == 0:
        print(f"  {label:<34} {float(val):.6f}")
    else:
        val = np.asarray(val)
        print(f"  {label:<34} shape={val.shape} nan={int(np.isnan(val).sum())}")


# 1) ergodic sensor model, a handful of spikes on one channel
n, d = 4, 3
A = rng.dirichlet(np.ones(n), size=n) * 0.2 + np.eye(n) * 0.8
A /= A.sum(1, keepdims=True)
means = rng.normal(0, 3, (n, d))
X, _ = gaussian_model("log", n, d, A, np.full(n, 1 / n), means).sample(
    2000, random_state=1)
X[[300, 1200, 1700], 1] += 60
print("ergodic model, 2000 frames, 3 spike frames")
for impl in ("log", "scaling"):
    m = gaussian_model(impl, n, d, A, np.full(n, 1 / n), means)
    report(f"{impl}: score", lambda: m.score(X))

# 2) left-right model, two glitch frames early in every utterance
n, d = 8, 3
A = np.zeros((n, n))
for i in range(n - 1):
    A[i, i], A[i, i + 1] = 0.9, 0.1
A[-1, -1] = 1.0
start = np.eye(n)[0]
means = np.arange(n)[:, None] * np.array([[6.0, 4.0, 5.0]])
proto = gaussian_model("log", n, d, A, start, means)
seqs = []
for k in range(10):
    s, _ = proto.sample(800, random_state=k)
    s[40:42] = means[-1] + rng.normal(0, 1, (2, d))
    seqs.append(s)
Xl, lengths = np.concatenate(seqs), [800] * 10
print("left-right model, 10 x 800 frames, 2 glitch frames each")
for impl in ("log", "scaling"):
    m = gaussian_model(impl, n, d, A, start, means, params="stmc",
                       n_iter=5, tol=-np.inf)
    report(f"{impl}: score", lambda: m.score(Xl, lengths))
    report(f"{impl}: predict_proba", lambda: m.predict_proba(Xl, lengths))
    report(f"{impl}: fit -> last log-likelihood",
           lambda: (m.fit(Xl, lengths), m.monitor_.history[-1])[1])

# 3) cost of the two paths on a clean 12-state batch
n, d = 12, 2
A = rng.dirichlet(np.ones(n), size=n) * 0.1 + np.eye(n) * 0.9
means = rng.normal(0, 4, (n, d))
Xc, _ = gaussian_model("log", n, d, A, np.full(n, 1 / n), means).sample(
    12000, random_state=3)
print("clean batch, 12 states, 12000 frames (fit 3 iters + predict_proba)")
for impl in ("log", "scaling"):
    m = gaussian_model(impl, n, d, A, np.full(n, 1 / n), means,
                       params="stmc", n_iter=3, tol=-np.inf)
    t0 = time.process_time()
    m.fit(Xc, [1500] * 8)
    m.predict_proba(Xc, [1500] * 8)
    print(f"  {impl:<8} cpu {time.process_time() - t0:.3f} s")
