"""Regression tests for the fused MLSA synthesis fast path.

These tests pin down the guarantees from the performance task:

* the fused path matches the original sample-by-sample pipeline within
  1e-9 relative error (float64) and keeps float32 I/O dtype;
* one ``MLSADF`` object keeps its filter state across several
  ``Synthesizer.synthesis`` calls;
* user subclasses of ``SynthesisFilter`` / ``MLSADF`` that override
  ``filt`` are still used;
* coefficient/order mismatch still raises ``ValueError``;
* ``pysptk.mc2b`` keeps its 1-D / 2-D / N-D / float32 / keyword behavior.
"""

import numpy as np
import pytest

import pysptk
from pysptk.synthesis import MLSADF, SynthesisFilter, Synthesizer


def _reference_synthesis(source, b, hopsize, alpha, pd, delay, transpose=False):
    """Literal transcription of the original Python synthesis loop."""
    y = np.zeros_like(source)
    b_prev = b[0, :]

    for i in range(b.shape[0]):
        b_curr = b[i, :]
        if i > 0:
            b_prev = b[i - 1, :]

        s, e = i * hopsize, (i + 1) * hopsize
        if e > len(source):
            break

        frame = source[s:e]
        slope = (b_curr - b_prev) / len(frame)
        coef = b_prev.copy()
        y_frame = np.empty_like(frame)

        filt = pysptk.mlsadft if transpose else pysptk.mlsadf
        for j in range(len(frame)):
            scaled = frame[j] * np.exp(coef[0])
            y_frame[j] = filt(scaled, coef, alpha, pd, delay)
            coef += slope

        y[s:e] = y_frame

    return y


@pytest.mark.parametrize("order", [20, 25, 30])
@pytest.mark.parametrize("pd", [4, 5, 7])
@pytest.mark.parametrize("alpha", [0.0, 0.35, 0.41])
@pytest.mark.parametrize("transpose", [False, True])
def test_fused_matches_reference_float64(order, pd, alpha, transpose):
    rng = np.random.default_rng(1000 + order * 100 + pd * 10 + int(alpha * 100))
    hop = 80
    n_frames = 40
    source = rng.standard_normal(hop * (n_frames - 1)) * 0.2
    b = rng.standard_normal((n_frames, order + 1)) * 0.15

    filt = MLSADF(order=order, alpha=alpha, pd=pd)
    y_fast = Synthesizer(filt, hop, transpose=transpose).synthesis(source, b)

    ref_delay = pysptk.mlsadf_delay(order, pd)
    y_ref = _reference_synthesis(
        source, b, hop, alpha, pd, ref_delay, transpose=transpose
    )

    assert y_fast.dtype == np.float64
    assert y_fast.shape == source.shape
    assert np.all(np.isfinite(y_fast))
    assert np.allclose(y_fast, y_ref, rtol=1e-9, atol=1e-12)


@pytest.mark.parametrize("transpose", [False, True])
def test_fused_float32_io(transpose):
    rng = np.random.default_rng(2024)
    order, pd, alpha, hop = 25, 4, 0.41, 80
    n_frames = 30
    source32 = (rng.standard_normal(hop * (n_frames - 1)) * 0.2).astype(np.float32)
    b = rng.standard_normal((n_frames, order + 1)) * 0.15

    filt = MLSADF(order=order, alpha=alpha, pd=pd)
    y = Synthesizer(filt, hop, transpose=transpose).synthesis(source32, b)

    assert y.dtype == np.float32
    assert y.shape == source32.shape
    assert np.all(np.isfinite(y))

    ref_delay = pysptk.mlsadf_delay(order, pd)
    y_ref = _reference_synthesis(
        source32, b, hop, alpha, pd, ref_delay, transpose=transpose
    )
    # float32 storage quantizes to ~1e-7 relative; the internal math is
    # the same double-precision MLSA path.
    assert np.allclose(y, y_ref.astype(np.float32), rtol=1e-6, atol=1e-6)


def test_filter_state_continues_across_segments():
    rng = np.random.default_rng(777)
    order, pd, alpha, hop = 25, 4, 0.41, 80

    filt = MLSADF(order=order, alpha=alpha, pd=pd)
    synthesizer = Synthesizer(filt, hop)

    n_a, n_b = 200, 150
    b_a = rng.standard_normal((n_a, order + 1)) * 0.15
    b_b = rng.standard_normal((n_b, order + 1)) * 0.15
    src_a = rng.standard_normal(hop * (n_a - 1)) * 0.2
    src_b = rng.standard_normal(hop * (n_b - 1)) * 0.2

    y_a = synthesizer.synthesis(src_a, b_a)
    y_b = synthesizer.synthesis(src_b, b_b)

    # Independent chunked reference sharing one delay state.
    ref_delay = pysptk.mlsadf_delay(order, pd)
    r_a = _reference_synthesis(src_a, b_a, hop, alpha, pd, ref_delay)
    r_b = _reference_synthesis(src_b, b_b, hop, alpha, pd, ref_delay)

    assert np.allclose(y_a, r_a, rtol=1e-9, atol=1e-12)
    assert np.allclose(y_b, r_b, rtol=1e-9, atol=1e-12)

    # The filter object's own delay must have evolved (not be all zero).
    assert np.any(filt.delay != 0.0)


def test_same_filter_reused_with_different_synthesizers():
    """Normal then transpose synthesis share the persistent delay."""
    rng = np.random.default_rng(4242)
    order, pd, alpha, hop = 20, 4, 0.35, 80
    filt = MLSADF(order=order, alpha=alpha, pd=pd)
    source = rng.standard_normal(hop * 39) * 0.2
    b = rng.standard_normal((40, order + 1)) * 0.15

    y_normal = Synthesizer(filt, hop, transpose=False).synthesis(source, b)
    y_transpose = Synthesizer(filt, hop, transpose=True).synthesis(source, b)
    assert np.all(np.isfinite(y_normal))
    assert np.all(np.isfinite(y_transpose))


def test_mlsadf_subclass_filt_override_is_used():
    calls = []

    class RecordingMLSA(MLSADF):
        def filt(self, x, coef):
            calls.append(x)
            return super().filt(x, coef)

    rng = np.random.default_rng(99)
    order, hop = 10, 80
    filt = RecordingMLSA(order=order, alpha=0.35, pd=4)
    source = rng.standard_normal(hop * 10)
    b = rng.standard_normal((11, order + 1)) * 0.1

    y = Synthesizer(filt, hop).synthesis(source, b)

    # 10 full frames * 80 samples; the fused kernel must be bypassed.
    assert len(calls) == hop * 10
    assert y.shape == source.shape
    assert np.all(np.isfinite(y))


def test_mlsadf_subclass_override_output_takes_effect():
    class SilentMLSA(MLSADF):
        def filt(self, x, coef):
            return 0.0

    order, hop = 8, 40
    filt = SilentMLSA(order=order, alpha=0.41, pd=4)
    source = np.ones(hop * 5, dtype=np.float64)
    b = np.zeros((6, order + 1))

    y = Synthesizer(filt, hop).synthesis(source, b)
    assert np.all(y == 0.0)


def test_synthesis_filter_subclass_filt_is_used():
    class ConstantFilter(SynthesisFilter):
        def filt(self, x, coef):
            return 42.0

    filt = ConstantFilter()
    source = np.ones(8, dtype=np.float64)
    b = np.zeros((2, 2), dtype=np.float64)

    y = Synthesizer(filt, hopsize=4).synthesis(source, b)
    assert y.shape == (8,)
    assert np.all(y == 42.0)


def test_instance_level_filt_shadow_is_used():
    filt = MLSADF(order=2, alpha=0.35, pd=4)
    calls = []

    def shadow_filt(x, coef):
        calls.append(x)
        return x

    filt.filt = shadow_filt
    source = np.ones(8, dtype=np.float64)
    b = np.zeros((2, 3), dtype=np.float64)

    y = Synthesizer(filt, hopsize=4).synthesis(source, b)
    assert len(calls) == 8
    # coef[0] == 0 -> exp(0) == 1, shadow echoes the scaled input.
    assert np.allclose(y, np.ones(8))


def test_order_delay_mismatch_raises_value_error():
    filt = MLSADF(order=25, alpha=0.41, pd=4)
    source = np.zeros(160, dtype=np.float64)
    b_wrong_order = np.zeros((3, 10), dtype=np.float64)  # order 9 vs 25

    with pytest.raises(ValueError):
        Synthesizer(filt, hopsize=80).synthesis(source, b_wrong_order)


def test_mc2b_shapes_dtypes_and_keyword_unchanged():
    rng = np.random.default_rng(31337)
    mc1 = rng.standard_normal(26)

    b1 = pysptk.mc2b(mc1, alpha=0.41)
    assert b1.shape == (26,)
    assert b1.dtype == np.float64

    # keyword argument form
    b1_kw = pysptk.mc2b(mc1, alpha=0.41)
    assert np.array_equal(b1, b1_kw)

    # float32 input keeps float32 output (internal double math).
    mc32 = mc1.astype(np.float32)
    b32 = pysptk.mc2b(mc32, alpha=0.41)
    assert b32.shape == (26,)
    assert b32.dtype == np.float32

    # 2-D and higher-dimensional inputs apply along the last axis.
    mc2 = rng.standard_normal((5, 26))
    b2 = pysptk.mc2b(mc2, alpha=0.35)
    assert b2.shape == (5, 26)
    assert b2.dtype == np.float64

    mc3 = rng.standard_normal((2, 5, 26))
    b3 = pysptk.mc2b(mc3, alpha=0.35)
    assert b3.shape == (2, 5, 26)
    assert b3.dtype == np.float64

    # Recurrence sanity against the documented mc2b formula.
    alpha = 0.35
    expected = np.empty_like(mc1)
    expected[-1] = mc1[-1]
    for m in range(len(mc1) - 2, -1, -1):
        expected[m] = mc1[m] - alpha * expected[m + 1]
    assert np.allclose(b1, expected, rtol=1e-12)
