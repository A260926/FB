"""End-to-end scheduling comparison without NumPy.

The legacy vocoder crosses into native code once per sample (Cython
``pysptk.mlsadf``), while the new path makes one native call per utterance.
ctypes call overhead is in the same ballpark as a Cython dispatch, so this
quantifies the end-to-end difference on 30 s of 16 kHz audio using only the
standard library.
"""

import ctypes
import math
import os
import random
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))

DOUBLE_P = ctypes.POINTER(ctypes.c_double)

sptk = ctypes.CDLL(os.path.join(HERE, "libsptk_mlsadf.dylib"))
sptk.mlsadf.argtypes = [
    ctypes.c_double, DOUBLE_P, ctypes.c_int, ctypes.c_double, ctypes.c_int,
    DOUBLE_P,
]
sptk.mlsadf.restype = ctypes.c_double
sptk.mlsadft.argtypes = sptk.mlsadf.argtypes
sptk.mlsadft.restype = ctypes.c_double

native = ctypes.CDLL(
    os.path.join(
        ROOT, "pysptk",
        next(
            n for n in os.listdir(os.path.join(ROOT, "pysptk"))
            if n.startswith("_mlsa_native")
        ),
    )
)
native.mlf_mlsadf_utterance.argtypes = [
    DOUBLE_P, DOUBLE_P, ctypes.c_ssize_t, DOUBLE_P, ctypes.c_ssize_t,
    ctypes.c_ssize_t, ctypes.c_int, ctypes.c_double, ctypes.c_int,
    DOUBLE_P, ctypes.c_int,
]
native.mlf_mlsadf_utterance.restype = None
native.mlf_mlsadf_delay_length.argtypes = [ctypes.c_int, ctypes.c_int]
native.mlf_mlsadf_delay_length.restype = ctypes.c_ssize_t

ORDER, PD, ALPHA, HOPSIZE = 25, 4, 0.41, 80
WIDTH = ORDER + 1
SECONDS = 30.0
FS = 16000
NSAMP = int(FS * SECONDS)
NFRAMES = NSAMP // HOPSIZE

rng = random.Random(1234)
source = (ctypes.c_double * NSAMP)(
    *[(rng.random() - 0.5) * 0.2 for _ in range(NSAMP)]
)
b = (ctypes.c_double * (NFRAMES * WIDTH))(
    *[(rng.random() - 0.5) * 0.3 for _ in range(NFRAMES * WIDTH)]
)


def old_path(transpose):
    """Mirror Synthesizer.synthesis_one_frame, one native call per sample."""
    delay_len = native.mlf_mlsadf_delay_length(ORDER, PD)
    delay = (ctypes.c_double * delay_len)()
    y = (ctypes.c_double * NSAMP)()
    coef = (ctypes.c_double * WIDTH)()
    slope = (ctypes.c_double * WIDTH)()
    fn = sptk.mlsadft if transpose else sptk.mlsadf

    for frame in range(NFRAMES):
        s = frame * HOPSIZE
        curr = frame * WIDTH
        prev = curr if frame == 0 else (frame - 1) * WIDTH
        for k in range(WIDTH):
            slope[k] = (b[curr + k] - b[prev + k]) / HOPSIZE
            coef[k] = b[prev + k]
        for j in range(HOPSIZE):
            scaled = source[s + j] * math.exp(coef[0])
            y[s + j] = fn(scaled, coef, ORDER, ALPHA, PD, delay)
            for k in range(WIDTH):
                coef[k] += slope[k]
    return y, delay


def new_path(transpose):
    delay_len = native.mlf_mlsadf_delay_length(ORDER, PD)
    delay = (ctypes.c_double * delay_len)()
    y = (ctypes.c_double * NSAMP)()
    native.mlf_mlsadf_utterance(
        y, source, NSAMP, b, NFRAMES, WIDTH, HOPSIZE, ALPHA, PD, delay,
        1 if transpose else 0,
    )
    return y, delay


for transpose in (False, True):
    # Warm up.
    old_path(transpose)
    new_path(transpose)

    t0 = time.perf_counter()
    y_old, d_old = old_path(transpose)
    t_old = time.perf_counter() - t0

    t0 = time.perf_counter()
    y_new, d_new = new_path(transpose)
    t_new = time.perf_counter() - t0

    mismatch = sum(
        1 for i in range(NSAMP) if y_old[i] != y_new[i]
    )
    d_mismatch = sum(
        1 for i in range(len(d_old)) if d_old[i] != d_new[i]
    )
    label = "transpose" if transpose else "normal   "
    print(
        f"{label}: old {t_old:.3f} s ({t_old / NSAMP * 1e9:.0f} ns/sample), "
        f"new {t_new:.4f} s ({t_new / NSAMP * 1e9:.1f} ns/sample), "
        f"speedup {t_old / t_new:.1f}x, RTF {t_old / SECONDS:.4f} -> "
        f"{t_new / SECONDS:.5f}, sample diffs {mismatch}, delay diffs "
        f"{d_mismatch}"
    )
