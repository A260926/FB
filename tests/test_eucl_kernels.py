"""Acceptance tests for the dtype-tolerant, batched Euclidean kernels.

Run with pytest (numpy + a built traj_dist required), or directly:

    python tests/test_eucl_kernels.py

The reference implementations below are independent pure-Python ports of the
original Cython kernels (same branches and rounding), used to check that the
optimized path stays within the required relative error and that float32 /
int32 / int64 inputs give the same answers as float64.
"""
import os
import resource
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import traj_dist.distance as tdist


# --------------------------------------------------------------------------
# Reference implementations (float64, mirroring the legacy Cython arithmetic)
# --------------------------------------------------------------------------

def ref_eucl(p, q):
    return float(np.sqrt((p[0] - q[0]) ** 2 + (p[1] - q[1]) ** 2))


def ref_point_to_seg(px, py, s1, s2):
    p1x, p1y = s1
    p2x, p2y = s2
    if p1x == p2x and p1y == p2y:
        return ref_eucl((px, py), (p1x, p1y))
    segl = ref_eucl((p1x, p1y), (p2x, p2y))
    dpx, dpy = p2x - p1x, p2y - p1y
    u = (((px - p1x) * dpx) + ((py - p1y) * dpy)) / (segl * segl)
    if u < 0.00001 or u > 1:
        return min(ref_eucl((px, py), (p1x, p1y)),
                   ref_eucl((px, py), (p2x, p2y)))
    ix, iy = p1x + u * dpx, p1y + u * dpy
    return ref_eucl((px, py), (ix, iy))


def ref_point_to_traj(p, t):
    px, py = p
    return min(ref_point_to_seg(px, py, t[k], t[k + 1])
               for k in range(len(t) - 1))


def ref_spd(t1, t2):
    return sum(ref_point_to_traj(t1[i], t2) for i in range(len(t1))) / len(t1)


def ref_sspd(t1, t2):
    return (ref_spd(t1, t2) + ref_spd(t2, t1)) / 2.0


def ref_hausdorff(t1, t2):
    h1 = max(ref_point_to_traj(p, t2) for p in t1)
    h2 = max(ref_point_to_traj(p, t1) for p in t2)
    return max(h1, h2)


def ref_discret_frechet(t0, t1):
    n0, n1 = len(t0), len(t1)
    C = np.zeros((n0 + 1, n1 + 1))
    C[1:, 0] = np.inf
    C[0, 1:] = np.inf
    for i in range(1, n0 + 1):
        for j in range(1, n1 + 1):
            e = ref_eucl(t0[i - 1], t1[j - 1])
            C[i, j] = max(e, min(C[i, j - 1], C[i - 1, j - 1], C[i - 1, j]))
    return float(C[n0, n1])


REFS = {"sspd": ref_sspd,
        "hausdorff": ref_hausdorff,
        "discret_frechet": ref_discret_frechet}


def random_trace(rng, n):
    steps = rng.normal(scale=12.0, size=(n, 2)) + rng.normal(scale=4.0, size=2)
    return rng.uniform(-2000, 2000, size=2) + np.cumsum(steps, axis=0)


def rel_err(a, b):
    if a == b:
        return 0.0
    return abs(a - b) / max(abs(a), abs(b), 1e-300)


def test_single_pair_matches_reference():
    rng = np.random.default_rng(20261212)
    worst = {m: 0.0 for m in REFS}
    for _ in range(300):
        a = random_trace(rng, int(rng.integers(2, 30)))
        b = random_trace(rng, int(rng.integers(2, 30)))
        for metric, ref in REFS.items():
            got = getattr(tdist, metric)(a, b)
            err = rel_err(got, ref(a, b))
            worst[metric] = max(worst[metric], err)
            assert isinstance(got, float)
            assert err <= 1e-9, (metric, got, ref(a, b), err)
    print("single-pair max rel err:", {k: "%.3e" % v for k, v in worst.items()})


def test_alternative_dtypes_accepted_and_equivalent():
    rng = np.random.default_rng(4242)
    for dtype in (np.float32, np.int32, np.int64, np.float64):
        a64 = random_trace(rng, 18)
        b64 = random_trace(rng, 23)
        if np.issubdtype(dtype, np.integer):
            a = np.rint(a64).astype(dtype)
            b = np.rint(b64).astype(dtype)
        else:
            a = a64.astype(dtype)
            b = b64.astype(dtype)
        for metric in REFS:
            direct = getattr(tdist, metric)(a, b)
            converted = getattr(tdist, metric)(a.astype(np.float64),
                                               b.astype(np.float64))
            assert direct == converted, (dtype, metric, direct, converted)
    # non-contiguous input must work too
    a = random_trace(rng, 12)
    b = random_trace(rng, 9)
    assert tdist.sspd(np.asfortranarray(a.astype(np.float32)),
                      b.astype(np.float32)) == tdist.sspd(a, b)


def test_cdist_pdist_shapes_and_values():
    rng = np.random.default_rng(7)
    la = [random_trace(rng, int(rng.integers(3, 25))) for _ in range(6)]
    lb = [random_trace(rng, int(rng.integers(3, 25))) for _ in range(8)]
    for metric, ref in REFS.items():
        M = tdist.cdist(la, lb, metric=metric)
        assert isinstance(M, np.ndarray) and M.shape == (6, 8)
        assert M.dtype == np.float64
        for i in range(6):
            for j in range(8):
                assert rel_err(M[i, j], ref(la[i], lb[j])) <= 1e-9

        P = tdist.pdist(la, metric=metric)
        assert isinstance(P, np.ndarray) and P.shape == (15,)
        assert P.dtype == np.float64
        im = 0
        for i in range(6):
            for j in range(i + 1, 6):
                assert rel_err(P[im], ref(la[i], la[j])) <= 1e-9
                im += 1

        # dtype-mixed batches (float32 batch vs int reference store)
        la32 = [t.astype(np.float32) for t in la]
        lb64 = [np.rint(t).astype(np.int64) for t in lb]
        M2 = tdist.cdist(la32, lb64, metric=metric)
        for i in range(6):
            for j in range(8):
                expected = getattr(tdist, metric)(
                    la32[i].astype(np.float64), lb64[j].astype(np.float64))
                assert M2[i, j] == expected


def test_other_metrics_still_available():
    rng = np.random.default_rng(11)
    a = random_trace(rng, 15)
    b = random_trace(rng, 12)
    # smoke tests: metrics outside the optimized trio keep working
    assert tdist.dtw(a, b) >= 0.0
    assert tdist.lcss(a, b, eps=100.0) >= 0.0
    assert tdist.edr(a, b, eps=100.0) >= 0.0
    assert tdist.erp(a, b, g=np.zeros(2)) >= 0.0
    assert tdist.frechet(a, b) >= 0.0
    # spherical variant of an optimized metric is untouched
    assert tdist.sspd(np.radians(a), np.radians(b), type_d="spherical") >= 0.0
    assert tdist.hausdorff(np.radians(a), np.radians(b),
                           type_d="spherical") >= 0.0


def test_long_route_rss_growth():
    rng = np.random.default_rng(99)
    a = random_trace(rng, 4000)
    b = random_trace(rng, 3600)

    def maxrss_mib():
        r = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
        return r / (1024.0 * 1024.0) if sys.platform == "darwin" else r / 1024.0

    before = maxrss_mib()
    for metric in REFS:
        d = getattr(tdist, metric)(a, b)
        assert np.isfinite(d)
    grew = maxrss_mib() - before
    print("long-route RSS growth: %.2f MiB" % grew)
    assert grew <= 24.0


def test_degenerate_and_short_trajectories():
    # zero-length segment and single-point trajectories must not crash
    a = np.array([[1.0, 1.0], [1.0, 1.0], [4.0, 5.0]])
    b = np.array([[0.0, 0.0], [3.0, 4.0]])
    for metric in REFS:
        v = getattr(tdist, metric)(a, b)
        assert np.isfinite(v)
    single = np.array([[7.0, -2.0]])
    assert np.isfinite(tdist.sspd(single, b))
    assert np.isfinite(tdist.hausdorff(single, b))
    assert np.isfinite(tdist.discret_frechet(single, b))


if __name__ == "__main__":
    for name, fn in sorted(globals().items()):
        if name.startswith("test_") and callable(fn):
            fn()
            print("PASS", name)
    print("all tests passed")
