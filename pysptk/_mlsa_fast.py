"""ctypes binding for the compiled MLSA block-processing core.

The numerical work lives in :mod:`pysptk._mlsa_native`, a plain shared
library with no CPython dependency (see ``_mlsa_core.c``).  Loading it via
:mod:`ctypes` keeps the build free of NumPy/Python header requirements while
still processing whole utterances in a single native call.
"""

import ctypes
import os
from importlib.util import find_spec

import numpy as np

_DOUBLE_P = ctypes.POINTER(ctypes.c_double)


def _load_library():
    try:
        spec = find_spec("pysptk._mlsa_native")
    except (ImportError, ValueError):
        spec = None
    if spec is not None and spec.origin is not None:
        path = spec.origin
    else:  # pragma: no cover - fallback for unusual install layouts
        here = os.path.dirname(os.path.abspath(__file__))
        candidates = [
            os.path.join(here, name)
            for name in os.listdir(here)
            if name.startswith("_mlsa_native") and name.endswith(
                (".so", ".dylib", ".dll", ".pyd")
            )
        ]
        if not candidates:
            raise ImportError("pysptk._mlsa_native shared library not found")
        path = candidates[0]

    lib = ctypes.CDLL(path)

    lib.mlf_valid_pade.argtypes = [ctypes.c_int]
    lib.mlf_valid_pade.restype = ctypes.c_int

    lib.mlf_mlsadf_delay_length.argtypes = [ctypes.c_int, ctypes.c_int]
    lib.mlf_mlsadf_delay_length.restype = ctypes.c_ssize_t

    lib.mlf_mlsadf_frame.argtypes = [
        _DOUBLE_P,  # y
        _DOUBLE_P,  # source
        ctypes.c_int,  # flen
        _DOUBLE_P,  # prev_b
        _DOUBLE_P,  # curr_b
        ctypes.c_int,  # order
        ctypes.c_double,  # alpha
        ctypes.c_int,  # pd
        _DOUBLE_P,  # delay
        ctypes.c_int,  # transpose
        _DOUBLE_P,  # coef scratch
        _DOUBLE_P,  # slope scratch
    ]
    lib.mlf_mlsadf_frame.restype = None

    lib.mlf_mlsadf_utterance.argtypes = [
        _DOUBLE_P,  # y
        _DOUBLE_P,  # source
        ctypes.c_ssize_t,  # nsamp
        _DOUBLE_P,  # b
        ctypes.c_ssize_t,  # nframes
        ctypes.c_ssize_t,  # width
        ctypes.c_int,  # hopsize
        ctypes.c_double,  # alpha
        ctypes.c_int,  # pd
        _DOUBLE_P,  # delay
        ctypes.c_int,  # transpose
    ]
    lib.mlf_mlsadf_utterance.restype = None

    lib.mlf_mc2b_inplace.argtypes = [
        _DOUBLE_P,
        ctypes.c_ssize_t,
        ctypes.c_ssize_t,
        ctypes.c_double,
    ]
    lib.mlf_mc2b_inplace.restype = None

    lib.mlf_excite_block.argtypes = [
        _DOUBLE_P,  # pitch
        ctypes.c_int,  # n
        _DOUBLE_P,  # out
        ctypes.c_int,  # fprd
        ctypes.c_int,  # iprd
        ctypes.c_int,  # gauss
        ctypes.c_int,  # seed
    ]
    lib.mlf_excite_block.restype = None

    return lib


_lib = _load_library()


def _ptr(array):
    """Return a raw double pointer to a C-contiguous float64 array."""
    return array.ctypes.data_as(_DOUBLE_P)


def mlsadf_delay_length(order, pd):
    if not _lib.mlf_valid_pade(pd):
        raise ValueError(
            "4, 5, 6 or 7 pade approximation is supported"
        )
    return int(_lib.mlf_mlsadf_delay_length(int(order), int(pd)))


def _mc2b_inplace(mc, alpha):
    if mc.dtype != np.float64 or not mc.flags.c_contiguous:
        raise TypeError("mc must be a C-contiguous float64 array")
    inner = mc.shape[-1]
    n_vec = mc.size // inner
    _lib.mlf_mc2b_inplace(_ptr(mc), inner, n_vec, float(alpha))


def _excite(pitch, out, fprd, iprd, gaussian, seed):
    if pitch.dtype != np.float64 or not pitch.flags.c_contiguous:
        raise TypeError("pitch must be a C-contiguous float64 array")
    if out.dtype != np.float64 or not out.flags.c_contiguous:
        raise TypeError("out must be a C-contiguous float64 array")
    _lib.mlf_excite_block(
        _ptr(pitch),
        int(len(pitch)),
        _ptr(out),
        int(fprd),
        int(iprd),
        1 if gaussian else 0,
        int(seed),
    )


def _filter_mlsa(source, b, delay, out, alpha, pd, hopsize, transpose):
    if source.dtype != np.float64 or not source.flags.c_contiguous:
        raise TypeError("source must be a C-contiguous float64 array")
    if b.dtype != np.float64 or not b.flags.c_contiguous or b.ndim != 2:
        raise TypeError("b must be a 2-d C-contiguous float64 array")
    if delay.dtype != np.float64 or not delay.flags.c_contiguous:
        raise TypeError("delay must be a C-contiguous float64 array")
    if out.dtype != np.float64 or not out.flags.c_contiguous:
        raise TypeError("out must be a C-contiguous float64 array")
    if not _lib.mlf_valid_pade(pd):
        raise ValueError(
            "4, 5, 6 or 7 pade approximation is supported"
        )

    order = b.shape[1] - 1
    expected = _lib.mlf_mlsadf_delay_length(order, pd)
    if delay.size != expected:
        raise ValueError("inconsistent delay length")
    if out.shape != source.shape:
        raise ValueError("out must have the same shape as source")
    if hopsize <= 0:
        raise ValueError("hopsize must be positive")

    # One native call for the whole utterance; all scratch storage lives on
    # the C side and is freed before returning.
    _lib.mlf_mlsadf_utterance(
        _ptr(out),
        _ptr(source),
        source.size,
        _ptr(b),
        b.shape[0],
        b.shape[1],
        int(hopsize),
        float(alpha),
        int(pd),
        _ptr(delay),
        1 if transpose else 0,
    )
