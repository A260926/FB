"""ABI smoke test for _mlsa_native using only the standard library.

Exercises the shared library through ctypes with plain ctypes arrays (no
NumPy), verifying symbol availability, signatures, delay-length math and
that the block routines run and update the delay state.
"""

import ctypes
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
_PKG_DIR = os.path.abspath(os.path.join(HERE, "..", "..", "pysptk"))
_candidates = [
    os.path.join(_PKG_DIR, name)
    for name in os.listdir(_PKG_DIR)
    if name.startswith("_mlsa_native")
    and name.endswith((".so", ".dylib", ".dll", ".pyd"))
]
if not _candidates:
    raise SystemExit("pysptk/_mlsa_native shared library not found")
lib = ctypes.CDLL(_candidates[0])

DOUBLE_P = ctypes.POINTER(ctypes.c_double)

lib.mlf_valid_pade.argtypes = [ctypes.c_int]
lib.mlf_valid_pade.restype = ctypes.c_int
lib.mlf_mlsadf_delay_length.argtypes = [ctypes.c_int, ctypes.c_int]
lib.mlf_mlsadf_delay_length.restype = ctypes.c_ssize_t
lib.mlf_mc2b_inplace.argtypes = [
    DOUBLE_P, ctypes.c_ssize_t, ctypes.c_ssize_t, ctypes.c_double
]
lib.mlf_mc2b_inplace.restype = None
lib.mlf_excite_block.argtypes = [
    DOUBLE_P, ctypes.c_int, DOUBLE_P, ctypes.c_int, ctypes.c_int,
    ctypes.c_int, ctypes.c_int,
]
lib.mlf_excite_block.restype = None
lib.mlf_mlsadf_frame.argtypes = [
    DOUBLE_P, DOUBLE_P, ctypes.c_int, DOUBLE_P, DOUBLE_P, ctypes.c_int,
    ctypes.c_double, ctypes.c_int, DOUBLE_P, ctypes.c_int, DOUBLE_P,
    DOUBLE_P,
]
lib.mlf_mlsadf_frame.restype = None

failures = []


def check(cond, msg):
    if not cond:
        failures.append(msg)
        print("FAIL:", msg)


# Pade validation and delay length.
for pd in (4, 5, 6, 7):
    check(lib.mlf_valid_pade(pd) == 1, f"pade {pd} should be valid")
for pd in (3, 8, 0, -1):
    check(lib.mlf_valid_pade(pd) == 0, f"pade {pd} should be invalid")

order, pd = 25, 4
expected_delay = 3 * (pd + 1) + pd * (order + 2)
check(
    lib.mlf_mlsadf_delay_length(order, pd) == expected_delay,
    "delay length formula",
)

# mc2b on a small vector, checked against the recurrence directly.
width = 6
mc_vals = [0.1, -0.2, 0.3, -0.05, 0.02, 0.7]
alpha = 0.41
mc = (ctypes.c_double * width)(*mc_vals)
lib.mlf_mc2b_inplace(mc, width, 1, alpha)
ref = list(mc_vals)
for m in range(width - 2, -1, -1):
    ref[m] = ref[m] - alpha * ref[m + 1]
for i in range(width):
    check(math.isclose(mc[i], ref[i], rel_tol=0.0, abs_tol=0.0),
          f"mc2b element {i}")

# 2-d batch mc2b: two contiguous rows.
batch = (ctypes.c_double * (2 * width))(*(mc_vals + mc_vals))
lib.mlf_mc2b_inplace(batch, width, 2, alpha)
for row in range(2):
    for i in range(width):
        check(
            math.isclose(batch[row * width + i], ref[i],
                         rel_tol=0.0, abs_tol=0.0),
            f"batch mc2b row {row} element {i}",
        )

# excite: deterministic pulse/noise sequence with the expected length.
nframes, hopsize = 5, 10
pitch = (ctypes.c_double * nframes)(0.0, 5.0, 0.0, 8.0, 4.0)
nsamp = hopsize * (nframes - 1)
out = (ctypes.c_double * nsamp)()
lib.mlf_excite_block(pitch, nframes, out, hopsize, 1, 0, 1)
check(len(out) == nsamp, "excite output length")
check(all(math.isfinite(v) for v in out), "excite finite")
# Unvoiced first frame is driven by mseq(): values must be +/-1.
check(all(v in (1.0, -1.0) for v in out[:hopsize]),
      "mseq unvoiced excitation is +/-1")

# MLSA frame filtering updates the delay and produces finite output.
delay_len = lib.mlf_mlsadf_delay_length(order, pd)
delay = (ctypes.c_double * delay_len)()
source = (ctypes.c_double * hopsize)(*[0.1 * (i - 5) for i in range(hopsize)])
prev_b = (ctypes.c_double * (order + 1))(*[0.0] * (order + 1))
curr_b = (ctypes.c_double * (order + 1))(*[0.01] * (order + 1))
y = (ctypes.c_double * hopsize)()
coef = (ctypes.c_double * (order + 1))()
slope = (ctypes.c_double * (order + 1))()
lib.mlf_mlsadf_frame(
    y, source, hopsize, prev_b, curr_b, order, 0.41, pd, delay, 0,
    coef, slope,
)
check(all(math.isfinite(v) for v in y), "normal MLSA frame finite")
delay_after_first = list(delay)

# Transposed structure on a fresh delay buffer.
delay_t = (ctypes.c_double * delay_len)()
y_t = (ctypes.c_double * hopsize)()
lib.mlf_mlsadf_frame(
    y_t, source, hopsize, prev_b, curr_b, order, 0.41, pd, delay_t, 1,
    coef, slope,
)
check(all(math.isfinite(v) for v in y_t), "transpose MLSA frame finite")

# State continuation: a second frame on the same delay must change state.
lib.mlf_mlsadf_frame(
    y, source, hopsize, curr_b, curr_b, order, 0.41, pd, delay, 0,
    coef, slope,
)
check(list(delay) != delay_after_first, "delay state advances across frames")

if failures:
    print(f"{len(failures)} ABI CHECK(S) FAILED")
    sys.exit(1)
print("ALL CTYPES ABI CHECKS PASSED")
