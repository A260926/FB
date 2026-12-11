#cython: language_level=3
#cython: boundscheck=False
#cython: wraparound=False

"""
Optimized Euclidean kernels for SSPD, Hausdorff and discrete Frechet.

Design notes
------------
* Coordinates are accepted in any dtype (float32 / float64 / int32 / int64);
  they are converted to float64 once per trajectory (zero-copy when the input
  is already a C-contiguous float64 array), never once per pair.
* Segment geometry (endpoints, direction, squared length, degenerate flag) is
  precomputed once per trajectory and reused across every comparison, which is
  what the micro-batch / distance-matrix workloads need.
* Inner loops work on squared distances, so each comparison performs a single
  sqrt (per point for SSPD, once overall for Hausdorff / discrete Frechet).
* The arithmetic is arranged to stay bit-identical to the legacy kernels:
  same branch tests (u < 1e-5 / u > 1), same segl*segl denominator rounding,
  same accumulation order; sqrt is strictly monotonic, so replacing
  min/max-over-distances by min/max-over-squared-distances plus one final sqrt
  picks the same extrema.
* Discrete Frechet uses two rolling rows instead of an (n0+1)*(n1+1) matrix,
  keeping the transient memory O(n) instead of O(n*m).
"""

from libc.stdlib cimport malloc, free
from libc.math cimport sqrt, fmin, fmax
from numpy.math cimport INFINITY

cimport numpy as np
import numpy as np


cdef double SENTINEL = 9e100


cdef struct SegPre:
    int n          # number of points
    int m          # number of segments (n - 1)
    double *sx
    double *sy
    double *ex
    double *ey
    double *dx
    double *dy
    double *seg2   # segl * segl, with segl = sqrt(dx*dx + dy*dy) (legacy rounding)
    unsigned char *deg


cdef np.ndarray[np.float64_t, ndim=2] coerce_f64(object t):
    """Return a C-contiguous float64 view/copy of t (one conversion per traj)."""
    if t.dtype == np.float64 and t.flags['C_CONTIGUOUS']:
        return t
    return np.ascontiguousarray(t, dtype=np.float64)


cdef inline double* flat0(np.ndarray[np.float64_t, ndim=2] t):
    cdef double[::1] v = t.reshape(t.shape[0] * 2)
    return &v[0]


cdef int build_prep(np.ndarray[np.float64_t, ndim=2] t, SegPre *p) except -1:
    cdef int n = t.shape[0]
    cdef int m = n - 1
    cdef int k
    cdef double sx, sy, ex, ey, dx, dy, segl
    cdef double *block
    cdef double[::1] flat

    p.n = n
    p.m = m
    p.sx = NULL
    p.sy = NULL
    p.ex = NULL
    p.ey = NULL
    p.dx = NULL
    p.dy = NULL
    p.seg2 = NULL
    p.deg = NULL
    if m <= 0:
        return 0

    flat = t.reshape(n * 2)
    block = <double *>malloc(7 * m * sizeof(double))
    if block == NULL:
        raise MemoryError("could not allocate segment precomputation")
    p.sx = block
    p.sy = block + m
    p.ex = block + 2 * m
    p.ey = block + 3 * m
    p.dx = block + 4 * m
    p.dy = block + 5 * m
    p.seg2 = block + 6 * m
    p.deg = <unsigned char *>malloc(m * sizeof(unsigned char))
    if p.deg == NULL:
        free(block)
        p.sx = NULL
        p.sy = NULL
        p.ex = NULL
        p.ey = NULL
        p.dx = NULL
        p.dy = NULL
        p.seg2 = NULL
        raise MemoryError("could not allocate segment precomputation")

    for k in range(m):
        sx = flat[2 * k]
        sy = flat[2 * k + 1]
        ex = flat[2 * (k + 1)]
        ey = flat[2 * (k + 1) + 1]
        dx = ex - sx
        dy = ey - sy
        p.sx[k] = sx
        p.sy[k] = sy
        p.ex[k] = ex
        p.ey[k] = ey
        p.dx[k] = dx
        p.dy[k] = dy
        segl = sqrt(dx * dx + dy * dy)
        p.seg2[k] = segl * segl
        p.deg[k] = <unsigned char>((sx == ex) & (sy == ey))
    return 0


cdef void free_prep(SegPre *p) nogil:
    if p.sx != NULL:
        free(p.sx)
    if p.deg != NULL:
        free(p.deg)
    p.sx = NULL
    p.sy = NULL
    p.ex = NULL
    p.ey = NULL
    p.dx = NULL
    p.dy = NULL
    p.seg2 = NULL
    p.deg = NULL
    p.m = 0


cdef inline double d2(double x1, double y1, double x2, double y2):
    cdef double dx = x1 - x2
    cdef double dy = y1 - y2
    return dx * dx + dy * dy


cdef inline double point_seg_d2(SegPre *p, int k,
                                double px, double py):
    """Squared point-to-segment distance; same branches as legacy _point_to_seg."""
    cdef double u, ix, iy
    if p.deg[k]:
        return d2(px, py, p.sx[k], p.sy[k])
    u = (((px - p.sx[k]) * p.dx[k]) + ((py - p.sy[k]) * p.dy[k])) / p.seg2[k]
    if u < 0.00001 or u > 1.0:
        return fmin(d2(px, py, p.sx[k], p.sy[k]),
                    d2(px, py, p.ex[k], p.ey[k]))
    ix = p.sx[k] + u * p.dx[k]
    iy = p.sy[k] + u * p.dy[k]
    return d2(px, py, ix, iy)


cdef inline double point_traj_d2(SegPre *p, double px, double py):
    """Minimum squared point-to-trajectory distance."""
    cdef int k
    cdef double best2 = INFINITY
    cdef double v
    if p.m == 0:
        return SENTINEL
    for k in range(p.m):
        v = point_seg_d2(p, k, px, py)
        if v < best2:
            best2 = v
    return best2


cdef double spd(SegPre *ref, double *q, int nq):
    """Mean point-to-trajectory distance from the points of q to ref."""
    cdef int i
    cdef double s = 0.0
    if ref.m == 0:
        return SENTINEL
    for i in range(nq):
        s += sqrt(point_traj_d2(ref, q[2 * i], q[2 * i + 1]))
    return s / nq


cdef double directed_hausdorff(SegPre *ref, double *q, int nq):
    cdef int i
    cdef double best2 = 0.0
    cdef double v
    if ref.m == 0:
        return SENTINEL
    for i in range(nq):
        v = point_traj_d2(ref, q[2 * i], q[2 * i + 1])
        if v > best2:
            best2 = v
    return sqrt(best2)


cdef double discret_frechet(double *a, int na, double *b, int nb,
                            double *prev, double *cur):
    """Discrete Frechet via a squared-distance DP on two rolling rows."""
    cdef int n1 = nb + 1
    cdef int i, j
    cdef double x0, y0, e, mn
    cdef double *tmp

    prev[0] = 0.0
    for j in range(1, n1):
        prev[j] = INFINITY

    for i in range(1, na + 1):
        x0 = a[2 * (i - 1)]
        y0 = a[2 * (i - 1) + 1]
        cur[0] = INFINITY
        for j in range(1, n1):
            e = d2(x0, y0, b[2 * (j - 1)], b[2 * (j - 1) + 1])
            mn = fmin(fmin(cur[j - 1], prev[j - 1]), prev[j])
            cur[j] = fmax(e, mn)
        tmp = prev
        prev = cur
        cur = tmp
    return sqrt(prev[nb])


cdef int prepare_list(list trajs, SegPre **preps, double ***raws,
                      list holders) except -1:
    """Convert each trajectory once, precompute segments, cache raw pointers."""
    cdef int n = len(trajs)
    cdef int i
    cdef np.ndarray[np.float64_t, ndim=2] t
    cdef SegPre *ps
    cdef double **rw

    preps[0] = NULL
    raws[0] = NULL
    if n == 0:
        return 0

    ps = <SegPre *>malloc(n * sizeof(SegPre))
    rw = <double **>malloc(n * sizeof(double *))
    if ps == NULL or rw == NULL:
        free(ps)
        free(rw)
        raise MemoryError("could not allocate batch precomputation")
    try:
        for i in range(n):
            t = coerce_f64(trajs[i])
            holders.append(t)
            build_prep(t, &ps[i])
            rw[i] = flat0(t)
    except Exception:
        for i in range(len(holders)):
            free_prep(&ps[i])
        free(ps)
        free(rw)
        raise
    preps[0] = ps
    raws[0] = rw
    return 0


cdef void release_list(SegPre *ps, double **rw, int n) nogil:
    cdef int i
    if ps != NULL:
        for i in range(n):
            free_prep(&ps[i])
        free(ps)
    if rw != NULL:
        free(rw)


# ---------------------------------------------------------------------------
# Single-pair public entry points
# ---------------------------------------------------------------------------

def pair_spd(object t1, object t2):
    cdef np.ndarray[np.float64_t, ndim=2] a = coerce_f64(t1)
    cdef np.ndarray[np.float64_t, ndim=2] b = coerce_f64(t2)
    cdef SegPre pa, pb
    cdef double[::1] fa = a.reshape(a.shape[0] * 2)
    build_prep(a, &pa)
    try:
        build_prep(b, &pb)
        try:
            return spd(&pb, &fa[0], pa.n)
        finally:
            free_prep(&pb)
    finally:
        free_prep(&pa)


def pair_sspd(object t1, object t2):
    cdef np.ndarray[np.float64_t, ndim=2] a = coerce_f64(t1)
    cdef np.ndarray[np.float64_t, ndim=2] b = coerce_f64(t2)
    cdef SegPre pa, pb
    cdef double[::1] fa = a.reshape(a.shape[0] * 2)
    cdef double[::1] fb = b.reshape(b.shape[0] * 2)
    build_prep(a, &pa)
    try:
        build_prep(b, &pb)
        try:
            return (spd(&pb, &fa[0], pa.n) + spd(&pa, &fb[0], pb.n)) / 2.0
        finally:
            free_prep(&pb)
    finally:
        free_prep(&pa)


def pair_directed_hausdorff(object t1, object t2):
    cdef np.ndarray[np.float64_t, ndim=2] a = coerce_f64(t1)
    cdef np.ndarray[np.float64_t, ndim=2] b = coerce_f64(t2)
    cdef SegPre pa, pb
    cdef double[::1] fa = a.reshape(a.shape[0] * 2)
    build_prep(a, &pa)
    try:
        build_prep(b, &pb)
        try:
            return directed_hausdorff(&pb, &fa[0], pa.n)
        finally:
            free_prep(&pb)
    finally:
        free_prep(&pa)


def pair_hausdorff(object t1, object t2):
    cdef np.ndarray[np.float64_t, ndim=2] a = coerce_f64(t1)
    cdef np.ndarray[np.float64_t, ndim=2] b = coerce_f64(t2)
    cdef SegPre pa, pb
    cdef double[::1] fa = a.reshape(a.shape[0] * 2)
    cdef double[::1] fb = b.reshape(b.shape[0] * 2)
    build_prep(a, &pa)
    try:
        build_prep(b, &pb)
        try:
            if pa.m == 0 or pb.m == 0:
                return SENTINEL
            return fmax(directed_hausdorff(&pb, &fa[0], pa.n),
                        directed_hausdorff(&pa, &fb[0], pb.n))
        finally:
            free_prep(&pb)
    finally:
        free_prep(&pa)


def pair_discret_frechet(object t0, object t1):
    cdef np.ndarray[np.float64_t, ndim=2] a = coerce_f64(t0)
    cdef np.ndarray[np.float64_t, ndim=2] b = coerce_f64(t1)
    cdef int na = a.shape[0]
    cdef int nb = b.shape[0]
    cdef double[::1] fa = a.reshape(na * 2)
    cdef double[::1] fb = b.reshape(nb * 2)
    cdef double *prev = <double *>malloc((nb + 1) * sizeof(double))
    cdef double *cur = <double *>malloc((nb + 1) * sizeof(double))
    if prev == NULL or cur == NULL:
        free(prev)
        free(cur)
        raise MemoryError("could not allocate discrete Frechet rows")
    try:
        return discret_frechet(&fa[0], na, &fb[0], nb, prev, cur)
    finally:
        free(prev)
        free(cur)


# ---------------------------------------------------------------------------
# Batch entry points: one Python call per distance matrix
# ---------------------------------------------------------------------------

def cdist_sspd(list la, list lb, double[:, ::1] out):
    cdef int na = len(la)
    cdef int nb = len(lb)
    cdef int i, j
    cdef SegPre *pa = NULL
    cdef SegPre *pb = NULL
    cdef double **ra = NULL
    cdef double **rb = NULL
    cdef list hold_a = []
    cdef list hold_b = []

    prepare_list(la, &pa, &ra, hold_a)
    try:
        prepare_list(lb, &pb, &rb, hold_b)
        try:
            for i in range(na):
                for j in range(nb):
                    out[i, j] = (spd(&pb[j], ra[i], pa[i].n)
                                 + spd(&pa[i], rb[j], pb[j].n)) / 2.0
        finally:
            release_list(pb, rb, nb)
    finally:
        release_list(pa, ra, na)


def cdist_hausdorff(list la, list lb, double[:, ::1] out):
    cdef int na = len(la)
    cdef int nb = len(lb)
    cdef int i, j
    cdef SegPre *pa = NULL
    cdef SegPre *pb = NULL
    cdef double **ra = NULL
    cdef double **rb = NULL
    cdef list hold_a = []
    cdef list hold_b = []

    prepare_list(la, &pa, &ra, hold_a)
    try:
        prepare_list(lb, &pb, &rb, hold_b)
        try:
            for i in range(na):
                for j in range(nb):
                    if pa[i].m == 0 or pb[j].m == 0:
                        out[i, j] = SENTINEL
                    else:
                        out[i, j] = fmax(
                            directed_hausdorff(&pb[j], ra[i], pa[i].n),
                            directed_hausdorff(&pa[i], rb[j], pb[j].n))
        finally:
            release_list(pb, rb, nb)
    finally:
        release_list(pa, ra, na)


def cdist_discret_frechet(list la, list lb, double[:, ::1] out):
    cdef int na = len(la)
    cdef int nb = len(lb)
    cdef int i, j, maxb
    cdef SegPre *pa = NULL
    cdef SegPre *pb = NULL
    cdef double **ra = NULL
    cdef double **rb = NULL
    cdef double *prev
    cdef double *cur
    cdef list hold_a = []
    cdef list hold_b = []

    prepare_list(la, &pa, &ra, hold_a)
    try:
        prepare_list(lb, &pb, &rb, hold_b)
        try:
            maxb = 0
            for j in range(nb):
                if pb[j].n > maxb:
                    maxb = pb[j].n
            prev = <double *>malloc((maxb + 1) * sizeof(double))
            cur = <double *>malloc((maxb + 1) * sizeof(double))
            if prev == NULL or cur == NULL:
                free(prev)
                free(cur)
                raise MemoryError("could not allocate discrete Frechet rows")
            try:
                for i in range(na):
                    for j in range(nb):
                        out[i, j] = discret_frechet(ra[i], pa[i].n,
                                                    rb[j], pb[j].n, prev, cur)
            finally:
                free(prev)
                free(cur)
        finally:
            release_list(pb, rb, nb)
    finally:
        release_list(pa, ra, na)


def pdist_sspd(list la, double[::1] out):
    cdef int n = len(la)
    cdef int i, j, im = 0
    cdef SegPre *pa = NULL
    cdef double **ra = NULL
    cdef list hold = []

    prepare_list(la, &pa, &ra, hold)
    try:
        for i in range(n):
            for j in range(i + 1, n):
                out[im] = (spd(&pa[j], ra[i], pa[i].n)
                           + spd(&pa[i], ra[j], pa[j].n)) / 2.0
                im += 1
    finally:
        release_list(pa, ra, n)


def pdist_hausdorff(list la, double[::1] out):
    cdef int n = len(la)
    cdef int i, j, im = 0
    cdef SegPre *pa = NULL
    cdef double **ra = NULL
    cdef list hold = []

    prepare_list(la, &pa, &ra, hold)
    try:
        for i in range(n):
            for j in range(i + 1, n):
                if pa[i].m == 0 or pa[j].m == 0:
                    out[im] = SENTINEL
                else:
                    out[im] = fmax(
                        directed_hausdorff(&pa[j], ra[i], pa[i].n),
                        directed_hausdorff(&pa[i], ra[j], pa[j].n))
                im += 1
    finally:
        release_list(pa, ra, n)


def pdist_discret_frechet(list la, double[::1] out):
    cdef int n = len(la)
    cdef int i, j, im = 0, maxn
    cdef SegPre *pa = NULL
    cdef double **ra = NULL
    cdef double *prev
    cdef double *cur
    cdef list hold = []

    prepare_list(la, &pa, &ra, hold)
    try:
        maxn = 0
        for i in range(n):
            if pa[i].n > maxn:
                maxn = pa[i].n
        prev = <double *>malloc((maxn + 1) * sizeof(double))
        cur = <double *>malloc((maxn + 1) * sizeof(double))
        if prev == NULL or cur == NULL:
            free(prev)
            free(cur)
            raise MemoryError("could not allocate discrete Frechet rows")
        try:
            for i in range(n):
                for j in range(i + 1, n):
                    out[im] = discret_frechet(ra[i], pa[i].n,
                                              ra[j], pa[j].n, prev, cur)
                    im += 1
        finally:
            free(prev)
            free(cur)
    finally:
        release_list(pa, ra, n)
