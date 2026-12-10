"""
Tests for the dtype-generic, memory-bounded Euclidean fast path.

Run directly (after building the Cython extensions):

    python tests/test_fast_euclidean.py

or with pytest:

    pytest tests/test_fast_euclidean.py

The original float64-only Cython kernels are kept in the package and used here
as the reference implementation, so these tests pin both numerical agreement
and the public API (signatures, return types, matrix shapes).
"""
import os
import resource
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

import traj_dist.distance as tdist
from traj_dist.cydist.sspd import c_e_sspd as ref_sspd
from traj_dist.cydist.hausdorff import c_e_hausdorff as ref_hausdorff
from traj_dist.cydist.discret_frechet import c_discret_frechet as ref_frechet

DTYPES = [np.float64, np.float32, np.int64, np.int32]
METRICS = ["sspd", "hausdorff", "discret_frechet"]
REF = {"sspd": ref_sspd, "hausdorff": ref_hausdorff, "discret_frechet": ref_frechet}
REL_TOL = 1e-9


def random_trace(rng, n, dtype):
    base = rng.normal(scale=50.0, size=(n, 2))
    base += rng.normal(scale=10.0, size=2)
    base = np.cumsum(base, axis=0)
    if np.issubdtype(dtype, np.integer):
        base = np.round(base * 10.0)
    return base.astype(dtype)


def rel_err(got, want):
    if want == 0.0:
        return abs(got - want)
    return abs(got - want) / abs(want)


def test_single_pair_all_dtypes():
    rng = np.random.default_rng(7)
    for da in DTYPES:
        for db in DTYPES:
            a = random_trace(rng, 17, da)
            b = random_trace(rng, 23, db)
            ref_a = a.astype(np.float64)
            ref_b = b.astype(np.float64)
            for metric in METRICS:
                got = getattr(tdist, metric)(a, b)
                want = REF[metric](ref_a, ref_b)
                assert isinstance(got, float), (metric, type(got))
                assert rel_err(got, want) < REL_TOL, (metric, da, db, got, want)


def test_float64_matches_reference_tightly():
    rng = np.random.default_rng(11)
    a = random_trace(rng, 20, np.float64)
    b = random_trace(rng, 25, np.float64)
    for metric in METRICS:
        got = getattr(tdist, metric)(a, b)
        want = REF[metric](a, b)
        assert rel_err(got, want) < 1e-12, (metric, got, want)


def test_non_contiguous_input_accepted():
    rng = np.random.default_rng(13)
    a = random_trace(rng, 30, np.float32)[::2]          # non-contiguous view
    b = random_trace(rng, 28, np.float32)[::2]
    assert not a.flags["C_CONTIGUOUS"]
    for metric in METRICS:
        got = getattr(tdist, metric)(a, b)
        want = REF[metric](np.ascontiguousarray(a).astype(np.float64),
                           np.ascontiguousarray(b).astype(np.float64))
        assert rel_err(got, want) < REL_TOL


def test_cdist_shapes_types_and_values():
    rng = np.random.default_rng(17)
    for dtype in DTYPES:
        l1 = [random_trace(rng, int(rng.integers(5, 25)), dtype) for _ in range(6)]
        l2 = [random_trace(rng, int(rng.integers(5, 25)), dtype) for _ in range(9)]
        for metric in METRICS:
            M = tdist.cdist(l1, l2, metric=metric)
            assert M.shape == (6, 9)
            assert M.dtype == np.float64
            for i in range(6):
                for j in range(9):
                    want = REF[metric](l1[i].astype(np.float64), l2[j].astype(np.float64))
                    assert rel_err(M[i, j], want) < REL_TOL, (metric, dtype, i, j)


def test_pdist_shapes_types_and_values():
    rng = np.random.default_rng(19)
    n = 8
    for dtype in DTYPES:
        trajs = [random_trace(rng, int(rng.integers(5, 25)), dtype) for _ in range(n)]
        for metric in METRICS:
            v = tdist.pdist(trajs, metric=metric)
            assert v.shape == (n * (n - 1) // 2,)
            assert v.dtype == np.float64
            k = 0
            for i in range(n):
                for j in range(i + 1, n):
                    want = REF[metric](trajs[i].astype(np.float64),
                                       trajs[j].astype(np.float64))
                    assert rel_err(v[k], want) < REL_TOL, (metric, dtype, i, j)
                    k += 1


def test_mixed_dtype_batch_fallback():
    rng = np.random.default_rng(23)
    l1 = [random_trace(rng, 12, np.float32), random_trace(rng, 14, np.int64)]
    l2 = [random_trace(rng, 13, np.float64), random_trace(rng, 11, np.int32)]
    for metric in METRICS:
        M = tdist.cdist(l1, l2, metric=metric)
        for i in range(2):
            for j in range(2):
                want = REF[metric](l1[i].astype(np.float64), l2[j].astype(np.float64))
                assert rel_err(M[i, j], want) < REL_TOL


def test_unsupported_dtype_raises_valueerror():
    a = np.zeros((4, 2), dtype=np.float16)
    b = np.ones((5, 2), dtype=np.float16)
    for metric in METRICS:
        try:
            getattr(tdist, metric)(a, b)
        except ValueError:
            pass
        else:
            raise AssertionError("%s accepted float16" % metric)


def test_other_metrics_and_spherical_unchanged():
    rng = np.random.default_rng(29)
    a = random_trace(rng, 16, np.float64)
    b = random_trace(rng, 18, np.float64)
    # Euclidean metrics outside the optimized trio keep their old path.
    assert np.isfinite(tdist.dtw(a, b))
    assert np.isfinite(tdist.lcss(a, b, eps=1000.0))
    assert np.isfinite(tdist.edr(a, b, eps=1000.0))
    assert np.isfinite(tdist.erp(a, b, g=np.zeros(2)))
    # Spherical versions of the touched metrics keep the geographical kernels.
    assert np.isfinite(tdist.sspd(a, b, type_d="spherical"))
    assert np.isfinite(tdist.hausdorff(a, b, type_d="spherical"))
    # Spherical discrete frechet is still explicitly unsupported.
    try:
        tdist.discret_frechet(a, b, type_d="spherical")
    except ValueError:
        pass
    else:
        raise AssertionError("spherical discret_frechet should be rejected")


def _maxrss_mib():
    r = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    return r / (1024.0 * 1024.0) if sys.platform == "darwin" else r / 1024.0


def test_long_routes_memory_bounded():
    rng = np.random.default_rng(31)
    long_a = random_trace(rng, 4000, np.float64)
    long_b = random_trace(rng, 3600, np.float64)
    # Warm allocators so the measurement reflects steady-state reuse.
    for metric in METRICS:
        getattr(tdist, metric)(long_a[:64], long_b[:64])
    before = _maxrss_mib()
    for metric in METRICS:
        d = getattr(tdist, metric)(long_a, long_b)
        assert np.isfinite(d)
    grew = _maxrss_mib() - before
    assert grew <= 24.0, "peak RSS grew by %.2f MiB" % grew


def _run_all():
    fns = [v for k, v in sorted(globals().items()) if k.startswith("test_") and callable(v)]
    for fn in fns:
        fn()
        print("ok  %s" % fn.__name__)
    print("\n%d tests passed" % len(fns))


if __name__ == "__main__":
    _run_all()
