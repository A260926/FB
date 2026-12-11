"""Tests for the block-processed MLSA vocoder fast path.

The fast path is validated against the original per-sample implementation.
A :class:`MLSADF` subclass that delegates back to ``super().filt`` forces the
:class:`Synthesizer` to take the reference per-sample loop, while a plain
:class:`MLSADF` takes the native block path.
"""

import numpy as np
import pysptk
import pytest

from pysptk.synthesis import MLSADF, Synthesizer, SynthesisFilter


class ReferenceMLSADF(MLSADF):
    """MLSADF that routes through the per-sample Python loop."""

    def filt(self, x, coef):
        return super().filt(x, coef)

    def filtt(self, x, coef):
        return super().filtt(x, coef)


class CountingMLSADF(MLSADF):
    """Subclass overriding filt; its implementation must actually be called."""

    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self.calls = 0

    def filt(self, x, coef):
        self.calls += 1
        return super().filt(x, coef)

    def filtt(self, x, coef):
        self.calls += 1
        return super().filtt(x, coef)


def _make_inputs(order, nframes=40, hopsize=80, dtype=np.float64, seed=1):
    rng = np.random.RandomState(seed)
    width = order + 1
    source = rng.randn(nframes * hopsize).astype(dtype)
    mc = (rng.randn(nframes, width) * 0.2).astype(np.float64)
    return source, mc


@pytest.mark.parametrize("order", [20, 25])
@pytest.mark.parametrize("pd", [4, 5, 7])
@pytest.mark.parametrize("alpha", [0.0, 0.35, 0.41])
@pytest.mark.parametrize("transpose", [False, True])
def test_fast_path_matches_per_sample(order, pd, alpha, transpose):
    hopsize = 80
    source, mc = _make_inputs(order)
    b = pysptk.mc2b(mc, alpha)

    fast = Synthesizer(MLSADF(order, alpha, pd=pd), hopsize,
                       transpose=transpose)
    ref = Synthesizer(ReferenceMLSADF(order, alpha, pd=pd), hopsize,
                      transpose=transpose)

    y_fast = fast.synthesis(source, b)
    y_ref = ref.synthesis(source, b)

    assert y_fast.dtype == np.float64
    # The block core is a transcription of the same SPTK arithmetic.
    assert np.array_equal(y_fast, y_ref)
    assert np.max(np.abs(y_fast - y_ref)) == 0.0


def test_delay_state_carries_across_segments():
    order, pd, alpha, hopsize = 25, 4, 0.41, 80
    source, mc = _make_inputs(order, nframes=40)
    b = pysptk.mc2b(mc, alpha)
    split = 17

    fast_one = Synthesizer(MLSADF(order, alpha, pd=pd), hopsize)
    fast_split = Synthesizer(MLSADF(order, alpha, pd=pd), hopsize)
    ref_split = Synthesizer(ReferenceMLSADF(order, alpha, pd=pd), hopsize)

    y_one = fast_one.synthesis(source, b)

    # Two consecutive synthesis() calls on the same filter object.
    y_a = fast_split.synthesis(source[: split * hopsize], b[:split])
    y_b = fast_split.synthesis(source[split * hopsize:], b[split:])
    y_split = np.concatenate([y_a, y_b])

    r_a = ref_split.synthesis(source[: split * hopsize], b[:split])
    r_b = ref_split.synthesis(source[split * hopsize:], b[split:])
    r_split = np.concatenate([r_a, r_b])

    assert np.array_equal(y_split, r_split)
    # Delay state must keep evolving rather than restarting at zero.
    assert np.any(fast_split.filt.delay != 0.0)
    # Splitting changes frame interpolation at the boundary, which is the
    # existing per-sample behaviour too; both implementations agree, and the
    # first segment is identical to the one-shot result.
    assert np.array_equal(y_a, y_one[: split * hopsize])


def test_float32_excitation_returns_float32():
    order, pd, alpha, hopsize = 25, 4, 0.41, 80
    source32, mc = _make_inputs(order, dtype=np.float32)
    b = pysptk.mc2b(mc, alpha)

    fast = Synthesizer(MLSADF(order, alpha, pd=pd), hopsize)
    ref = Synthesizer(ReferenceMLSADF(order, alpha, pd=pd), hopsize)

    y_fast = fast.synthesis(source32, b)
    y_ref = ref.synthesis(source32, b)

    assert y_fast.dtype == np.float32
    assert y_ref.dtype == np.float32
    assert np.array_equal(y_fast, y_ref)


def test_order_mismatch_raises_value_error():
    order, hopsize = 25, 80
    source, mc = _make_inputs(order)
    b = pysptk.mc2b(mc, 0.41)

    fast = Synthesizer(MLSADF(order, 0.41, pd=4), hopsize)
    # Coefficients carry one more coefficient than the filter expects.
    b_wrong = np.concatenate([b, np.ones((b.shape[0], 1))], axis=1)
    with pytest.raises(ValueError):
        fast.synthesis(source, b_wrong)


def test_subclass_override_is_used():
    order, pd, alpha, hopsize = 25, 4, 0.41, 80
    source, mc = _make_inputs(order)
    b = pysptk.mc2b(mc, alpha)

    filt = CountingMLSADF(order, alpha, pd=pd)
    syn = Synthesizer(filt, hopsize)
    syn.synthesis(source, b)
    assert filt.calls == source.size

    filt_t = CountingMLSADF(order, alpha, pd=pd)
    syn_t = Synthesizer(filt_t, hopsize, transpose=True)
    syn_t.synthesis(source, b)
    assert filt_t.calls == source.size


def test_non_mlsa_filter_unaffected():
    # GLSADF is not an MLSADF and must keep using the generic loop.
    from pysptk.synthesis import GLSADF

    order, hopsize = 25, 80
    rng = np.random.RandomState(2)
    source = rng.randn(20 * hopsize)
    gamma = -0.5
    stage = int(round(-1.0 / gamma))
    mgc = rng.randn(20, order + 1) * 0.2
    b = pysptk.mgc2b(mgc, 0.0, gamma)

    syn = Synthesizer(GLSADF(order, stage=stage), hopsize)
    y = syn.synthesis(source, b)
    assert y.shape == source.shape
    assert np.all(np.isfinite(y))


@pytest.mark.parametrize("ndim", [1, 2, 3])
def test_mc2b_shapes_and_dtype(ndim):
    rng = np.random.RandomState(3)
    shape = (4, 3, 6)[:ndim]
    mc64 = rng.randn(*shape)
    b64 = pysptk.mc2b(mc64, alpha=0.41)
    assert b64.shape == mc64.shape
    assert b64.dtype == np.float64

    # Input must not be modified.
    mc_copy = mc64.copy()
    pysptk.mc2b(mc64, alpha=0.41)
    assert np.array_equal(mc64, mc_copy)

    # float32 in -> float32 out, matching the decorator-based behaviour.
    mc32 = mc64.astype(np.float32)
    b32 = pysptk.mc2b(mc32, alpha=0.41)
    assert b32.dtype == np.float32
    assert np.allclose(b32, b64.astype(np.float32), atol=1e-6)

    # Keyword argument form.
    b_kw = pysptk.mc2b(mc=mc64, alpha=0.41)
    assert np.array_equal(b_kw, b64)


def test_mc2b_matches_reference_recurrence():
    rng = np.random.RandomState(4)
    alpha = 0.35
    mc = rng.randn(5, 7)
    b = pysptk.mc2b(mc, alpha)
    ref = np.empty_like(mc)
    for row in range(mc.shape[0]):
        m = mc.shape[1] - 1
        ref[row, m] = mc[row, m]
        for k in range(m - 1, -1, -1):
            ref[row, k] = mc[row, k] - alpha * ref[row, k + 1]
    assert np.array_equal(b, ref)


@pytest.mark.parametrize("gaussian", [False, True])
@pytest.mark.parametrize("seed", [1, 2, 7])
def test_excite_block(gaussian, seed):
    hopsize = 80
    rng = np.random.RandomState(5)
    pitch = np.where(rng.rand(30) < 0.3, 0.0,
                     40.0 + 80.0 * rng.rand(30))

    e = pysptk.excite(pitch, hopsize, gaussian=gaussian, seed=seed)
    assert e.dtype == np.float64
    assert e.shape == (hopsize * (len(pitch) - 1),)
    assert np.all(np.isfinite(e))

    # Deterministic for the same arguments.
    e2 = pysptk.excite(pitch, hopsize, gaussian=gaussian, seed=seed)
    assert np.array_equal(e, e2)

    if not gaussian:
        # M-sequence excitation for unvoiced frames is +/-1.
        unvoiced = np.repeat(pitch[:-1] == 0.0, hopsize)
        assert np.all(np.isin(e[unvoiced], (-1.0, 1.0)))


def test_base_synthesis_filter_contract():
    # The abstract interface itself stays importable and constructible.
    f = SynthesisFilter()
    with pytest.raises(NotImplementedError):
        f.filtt(0.0, np.zeros(3))
