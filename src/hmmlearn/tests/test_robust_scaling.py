"""
Regression tests for the overflow/underflow-safe ``implementation="scaling"``
forward-backward kernels.

The scenarios mirror the batch-scoring incidents described in the task:

* a diag Gaussian sensor stream with a few channel spikes (12/1);
* a full-covariance model with a frame dropped to a constant outrageous
  value (12/2);
* a left-right gesture/voice model with glitch frames that look like a
  later state, including the EM trajectory (12/4);
* Poisson and Categorical emissions on corrupted frames.

For every scenario the stabilized scaling implementation must agree with
the untouched ``implementation="log"`` reference inside the task's
tolerances and must never produce NaN/inf.
"""

import numpy as np
import pytest
from numpy.testing import assert_allclose

from hmmlearn import hmm


RTOL_SCORE = 1e-9
ATOL_POSTERIOR = 1e-7
RTOL_EM = 1e-6


def _diag_model(implementation, n_components, n_features, transmat,
                startprob, means, covars=None, **kwargs):
    model = hmm.GaussianHMM(
        n_components, covariance_type="diag", init_params="",
        implementation=implementation, **kwargs)
    model.startprob_ = startprob
    model.transmat_ = transmat
    model.means_ = means
    model.covars_ = (np.ones((n_components, n_features))
                     if covars is None else covars)
    return model


def _ergodic_transmat(n, rng, self_weight=0.8):
    a = rng.dirichlet(np.ones(n), size=n) * 0.2 + np.eye(n) * self_weight
    return a / a.sum(axis=1, keepdims=True)


def test_diag_gaussian_spike_frames_match_log():
    rng = np.random.default_rng(7)
    n, d, t = 5, 3, 2000
    a = _ergodic_transmat(n, rng)
    pi = np.full(n, 1.0 / n)
    means = rng.normal(0, 3, (n, d))

    proto = _diag_model("log", n, d, a, pi, means)
    X, _ = proto.sample(t, random_state=1)
    X[[300, 1200, 1700], 1] += 60.0

    scaling = _diag_model("scaling", n, d, a, pi, means)
    log_impl = _diag_model("log", n, d, a, pi, means)

    s_scale, post_scale = scaling.score_samples(X)
    s_log, post_log = log_impl.score_samples(X)

    assert np.isfinite(s_scale)
    assert np.isfinite(post_scale).all()
    assert_allclose(s_scale, s_log, rtol=RTOL_SCORE)
    assert_allclose(post_scale, post_log, atol=ATOL_POSTERIOR)
    assert_allclose(post_scale.sum(axis=1), np.ones(t), atol=1e-12)


def test_full_covariance_constant_dropout_frame_matches_log():
    rng = np.random.default_rng(12)
    n, d, t = 3, 2, 800
    a = _ergodic_transmat(n, rng, self_weight=0.9)
    pi = np.full(n, 1.0 / n)
    means = rng.normal(0, 2, (n, d))
    base_cov = np.array([[1.0, 0.25], [0.25, 1.0]])
    covars = np.tile(base_cov, (n, 1, 1))

    proto = hmm.GaussianHMM(n, covariance_type="full", init_params="",
                             implementation="log")
    proto.startprob_, proto.transmat_ = pi, a
    proto.means_, proto.covars_ = means, covars

    X, _ = proto.sample(t, random_state=3)
    # A whole frame collapses to the same outrageous constant.
    X[500] = np.full(d, 1.0e4)
    X[501] = np.full(d, -1.0e4)

    scaling = hmm.GaussianHMM(n, covariance_type="full", init_params="",
                              implementation="scaling")
    scaling.startprob_, scaling.transmat_ = pi, a
    scaling.means_, scaling.covars_ = means, covars
    log_impl = hmm.GaussianHMM(n, covariance_type="full", init_params="",
                               implementation="log")
    log_impl.startprob_, log_impl.transmat_ = pi, a
    log_impl.means_, log_impl.covars_ = means, covars

    s_scale, post_scale = scaling.score_samples(X)
    s_log, post_log = log_impl.score_samples(X)

    assert np.isfinite(s_scale)
    assert np.isfinite(post_scale).all()
    assert_allclose(s_scale, s_log, rtol=RTOL_SCORE)
    assert_allclose(post_scale, post_log, atol=ATOL_POSTERIOR)


def _left_right_batch(rng, n=8, d=3, seq_len=500, n_seq=4):
    a = np.zeros((n, n))
    for i in range(n - 1):
        a[i, i], a[i, i + 1] = 0.9, 0.1
    a[-1, -1] = 1.0
    start = np.eye(n)[0]
    scales = np.array([6.0, 4.0, 5.0])
    means = np.arange(n)[:, None] * scales[None, :]

    proto = _diag_model("log", n, d, a, start, means)
    sequences, lengths = [], []
    for k in range(n_seq):
        seq, _ = proto.sample(seq_len, random_state=k)
        seq[40:42] = means[-1] + rng.normal(0, 1, (2, d))
        sequences.append(seq)
        lengths.append(seq_len)
    return np.concatenate(sequences), np.asarray(lengths), a, start, means


def test_left_right_glitch_batch_parity():
    rng = np.random.default_rng(21)
    X, lengths, a, start, means = _left_right_batch(rng)

    scaling = _diag_model("scaling", 8, 3, a, start, means)
    log_impl = _diag_model("log", 8, 3, a, start, means)

    s_scale, post_scale = scaling.score_samples(X, lengths)
    s_log, post_log = log_impl.score_samples(X, lengths)

    assert np.isfinite(s_scale)
    assert np.isfinite(post_scale).all()
    assert_allclose(s_scale, s_log, rtol=RTOL_SCORE)
    assert_allclose(post_scale, post_log, atol=ATOL_POSTERIOR)


def test_left_right_glitch_em_matches_log_trajectory():
    rng = np.random.default_rng(33)
    X, lengths, a, start, means = _left_right_batch(
        rng, n=8, d=3, seq_len=500, n_seq=4)
    n_iter = 4

    def fresh(implementation):
        model = _diag_model(
            implementation, 8, 3, a.copy(), start.copy(), means.copy(),
            params="stmc", n_iter=n_iter, tol=-np.inf, random_state=0)
        return model

    scaling = fresh("scaling")
    log_impl = fresh("log")
    scaling.fit(X, lengths)
    log_impl.fit(X, lengths)

    hist_scale = np.asarray(scaling.monitor_.history, dtype=float)
    hist_log = np.asarray(log_impl.monitor_.history, dtype=float)
    assert hist_scale.shape == hist_log.shape == (n_iter,)
    assert np.isfinite(hist_scale).all()
    assert_allclose(hist_scale, hist_log, rtol=RTOL_EM)

    assert_allclose(scaling.startprob_, log_impl.startprob_, rtol=RTOL_EM,
                    atol=1e-10)
    assert_allclose(scaling.transmat_, log_impl.transmat_, rtol=RTOL_EM,
                    atol=1e-10)
    assert_allclose(scaling.means_, log_impl.means_, rtol=RTOL_EM,
                    atol=1e-10)
    assert_allclose(scaling._covars_, log_impl._covars_, rtol=RTOL_EM,
                    atol=1e-10)

    # The trained scaling model must still score cleanly without NaNs.
    s, post = scaling.score_samples(X, lengths)
    assert np.isfinite(s)
    assert np.isfinite(post).all()


def test_poisson_bad_frames_match_log_and_fit():
    rng = np.random.default_rng(44)
    n, n_features, t = 3, 2, 600
    a = _ergodic_transmat(n, rng)
    pi = np.full(n, 1.0 / n)
    lambdas = np.array([[2.0, 3.0], [8.0, 2.0], [3.0, 9.0]])

    proto = hmm.PoissonHMM(n, init_params="", implementation="log")
    proto.startprob_, proto.transmat_ = pi, a
    proto.lambdas_ = lambdas
    X, _ = proto.sample(t, random_state=5)
    X[100] = [500, 500]
    X[300] = [1000, 1000]

    scaling = hmm.PoissonHMM(n, init_params="", implementation="scaling",
                             n_iter=3, tol=-np.inf, random_state=0)
    scaling.startprob_, scaling.transmat_ = pi, a
    scaling.lambdas_ = lambdas
    log_impl = hmm.PoissonHMM(n, init_params="", implementation="log",
                              n_iter=3, tol=-np.inf, random_state=0)
    log_impl.startprob_, log_impl.transmat_ = pi, a
    log_impl.lambdas_ = lambdas

    s_scale, post_scale = scaling.score_samples(X)
    s_log, post_log = log_impl.score_samples(X)
    assert np.isfinite(s_scale)
    assert np.isfinite(post_scale).all()
    assert_allclose(s_scale, s_log, rtol=RTOL_SCORE)
    assert_allclose(post_scale, post_log, atol=ATOL_POSTERIOR)

    scaling.fit(X)
    assert np.isfinite(scaling.monitor_.history).all()
    assert np.isfinite(scaling.lambdas_).all()


def test_categorical_scaling_matches_log():
    rng = np.random.default_rng(55)
    n, n_features, t = 4, 6, 600
    a = _ergodic_transmat(n, rng)
    pi = np.full(n, 1.0 / n)
    emissionprob = rng.dirichlet(np.ones(n_features), size=n)

    proto = hmm.CategoricalHMM(n, n_features=n_features, init_params="",
                               implementation="log")
    proto.startprob_, proto.transmat_ = pi, a
    proto.emissionprob_ = emissionprob
    X, _ = proto.sample(t, random_state=6)

    scaling = hmm.CategoricalHMM(n, n_features=n_features, init_params="",
                                 implementation="scaling")
    scaling.startprob_, scaling.transmat_ = pi, a
    scaling.emissionprob_ = emissionprob
    log_impl = hmm.CategoricalHMM(n, n_features=n_features, init_params="",
                                  implementation="log")
    log_impl.startprob_, log_impl.transmat_ = pi, a
    log_impl.emissionprob_ = emissionprob

    s_scale, post_scale = scaling.score_samples(X)
    s_log, post_log = log_impl.score_samples(X)
    assert np.isfinite(s_scale)
    assert np.isfinite(post_scale).all()
    assert_allclose(s_scale, s_log, rtol=RTOL_SCORE)
    assert_allclose(post_scale, post_log, atol=ATOL_POSTERIOR)


@pytest.mark.parametrize("covariance_type", ["diag", "full", "spherical",
                                              "tied"])
def test_clean_data_unchanged_across_covariance_types(covariance_type):
    rng = np.random.default_rng(66)
    n, d, t = 3, 2, 400
    a = _ergodic_transmat(n, rng)
    pi = np.full(n, 1.0 / n)
    means = rng.normal(0, 2, (n, d))
    if covariance_type == "diag":
        covars = np.full((n, d), 0.5)
    elif covariance_type == "spherical":
        covars = np.full(n, 0.7)
    elif covariance_type == "tied":
        covars = np.array([[0.8, 0.1], [0.1, 0.8]])
    else:
        covars = np.tile(np.array([[0.8, 0.1], [0.1, 0.8]]), (n, 1, 1))

    kw = dict(covariance_type=covariance_type, init_params="")
    scaling = hmm.GaussianHMM(n, implementation="scaling", **kw)
    log_impl = hmm.GaussianHMM(n, implementation="log", **kw)
    scaling.startprob_, scaling.transmat_ = pi, a
    scaling.means_, scaling.covars_ = means, covars
    log_impl.startprob_, log_impl.transmat_ = pi, a
    log_impl.means_, log_impl.covars_ = means, covars

    X, _ = scaling.sample(t, random_state=7)
    s_scale, post_scale = scaling.score_samples(X)
    s_log, post_log = log_impl.score_samples(X)
    assert_allclose(s_scale, s_log, rtol=1e-10)
    assert_allclose(post_scale, post_log, atol=1e-9)
