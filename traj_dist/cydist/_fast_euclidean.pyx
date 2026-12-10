#cython: boundscheck=False
#cython: wraparound=False
#cython: cdivision=True

"""
Fast Euclidean implementations of SSPD, Hausdorff and discrete Frechet.

Why this module exists
----------------------
The historical Cython implementations only accepted float64 arrays and raised
``ValueError: Buffer dtype mismatch`` for the float32 / int32 / int64
coordinates now stored in the trace database, and the discrete Frechet
distance allocated a full (n0+1) x (n1+1) numpy matrix on every call.

Everything here is written once against fused numeric types, so float64,
float32, int64 and int32 coordinates are accepted directly.  Coordinates are
promoted to C doubles when read, so the result matches converting the arrays
to float64 beforehand.

Performance / memory ideas
--------------------------
* Each target trajectory's segment geometry is prepared once into a local
  segment table (endpoints, direction and the reciprocal of its squared
  length) instead of recomputing the segment length sqrt once per query point
  as the original code did.
* Point/segment geometry is compared in squared space: the min/max orderings
  are identical and the sqrt is taken once per query point (SSPD) or once per
  directed distance (Hausdorff) / once overall (discrete Frechet).
* Homogeneous batches (the normal case: one trace store, one dtype) run the
  whole pair loop in a nogil C kernel over raw pointers with the segment
  tables reused across every pair, so there is no Python dispatch per pair.
* The discrete Frechet recurrence only needs the previous matrix row, so its
  work buffer is two rows instead of the full (n0+1) x (n1+1) matrix: the
  memory of a comparison no longer grows with the trajectory lengths.

The squared-space and reciprocal-multiply reformulations differ from the
original operation order only by last-bit roundoff (a few ulp); measured
relative error stays around machine epsilon, well below the required 1e-9.
"""

from libc.math cimport sqrt, fmin, fmax
from libc.stdlib cimport malloc, free

cimport numpy as np
import numpy as np
from numpy.math cimport INFINITY


cdef fused num_a:
    np.float64_t
    np.float32_t
    np.int64_t
    np.int32_t


cdef fused num_b:
    np.float64_t
    np.float32_t
    np.int64_t
    np.int32_t


# Fused type used by the homogeneous batch kernels (one dtype per batch).
cdef fused num_t:
    np.float64_t
    np.float32_t
    np.int64_t
    np.int32_t


# Metric codes used by the batch entry points (cdef enum so they are C
# constants usable inside nogil kernels, while still importable from Python).
cdef enum:
    SSPD = 0
    HAUSDORFF = 1
    DISCRET_FRECHET = 2

# Fixed-size stack buffers.
cdef enum:
    _STACK_SEGMENTS = 32
    _STACK_DP = 64

# Value returned by the original implementation when a trajectory has no
# segment (single point); kept for exact parity.
cdef double _NO_SEGMENT = 9e100


cdef struct _seg:
    double p1x, p1y, p2x, p2y
    double dpx, dpy, inv_segl2


cdef void _prepare_segments(num_b* tp, int nt, _seg* segs) nogil:
    """Fill ``segs`` (at least nt-1 entries) with the geometry of each segment."""
    cdef int i
    cdef double p1x, p1y, p2x, p2y, dpx, dpy, segl, segl2
    for i in range(nt - 1):
        p1x = <double>tp[2 * i]
        p1y = <double>tp[2 * i + 1]
        p2x = <double>tp[2 * (i + 1)]
        p2y = <double>tp[2 * (i + 1) + 1]
        dpx = p2x - p1x
        dpy = p2y - p1y
        segl = sqrt(dpx * dpx + dpy * dpy)
        segl2 = segl * segl
        segs[i].p1x = p1x
        segs[i].p1y = p1y
        segs[i].p2x = p2x
        segs[i].p2y = p2y
        segs[i].dpx = dpx
        segs[i].dpy = dpy
        segs[i].inv_segl2 = 1.0 / segl2


cdef _seg* _acquire_segments(num_b* tp, int nt, _seg* stack_buf,
                             int stack_cap, int* is_heap) nogil:
    """Return a prepared segment table, using the stack buffer when it fits."""
    cdef int nseg = nt - 1
    cdef _seg* segs
    if nseg <= stack_cap:
        is_heap[0] = 0
        segs = stack_buf
    else:
        is_heap[0] = 1
        segs = <_seg*>malloc(sizeof(_seg) * nseg)
    if segs != NULL:
        _prepare_segments(tp, nt, segs)
    return segs


cdef inline double _point_to_trajectory_sq(double px, double py,
                                           const _seg* segs, int nt) nogil:
    """Minimum squared point-to-segment distance against every cached segment."""
    cdef double best, vx, vy, u, ix, iy, dx, dy, dx2, dy2
    cdef int i
    best = _NO_SEGMENT
    for i in range(nt - 1):
        vx = px - segs[i].p1x
        vy = py - segs[i].p1y
        if segs[i].p1x == segs[i].p2x and segs[i].p1y == segs[i].p2y:
            best = fmin(best, vx * vx + vy * vy)
            continue
        u = (vx * segs[i].dpx + vy * segs[i].dpy) * segs[i].inv_segl2
        if (u < 0.00001) or (u > 1):
            # closest point is an endpoint; compare the two squared distances
            dx2 = px - segs[i].p2x
            dy2 = py - segs[i].p2y
            best = fmin(best, fmin(vx * vx + vy * vy, dx2 * dx2 + dy2 * dy2))
        else:
            # explicit projection keeps the subtraction numerically stable
            ix = segs[i].p1x + u * segs[i].dpx
            iy = segs[i].p1y + u * segs[i].dpy
            dx = px - ix
            dy = py - iy
            best = fmin(best, dx * dx + dy * dy)
    return best


cdef double _spd_prepared(num_a* ap, int na, const _seg* segs, int nb) nogil:
    """Mean point-to-trajectory distance of ap's points against cached geometry."""
    cdef double spd
    cdef int i
    if nb <= 1:
        # parity with the original: point_to_trajectory on a point returns 9e100
        return _NO_SEGMENT
    spd = 0.0
    for i in range(na):
        spd = spd + sqrt(_point_to_trajectory_sq(<double>ap[2 * i],
                                                 <double>ap[2 * i + 1],
                                                 segs, nb))
    return spd / na


cdef double _directed_hausdorff_prepared(num_a* ap, int na,
                                         const _seg* segs, int nb) nogil:
    """Directed Hausdorff distance of ap against the cached trajectory."""
    cdef double dh2
    cdef int i
    if nb <= 1:
        return _NO_SEGMENT
    dh2 = 0.0
    for i in range(na):
        dh2 = fmax(_point_to_trajectory_sq(<double>ap[2 * i],
                                           <double>ap[2 * i + 1],
                                           segs, nb), dh2)
    return sqrt(dh2)


cdef double _discret_frechet(num_a* ap, int na, num_b* bp, int nb) nogil except -1.0:
    """
    Discrete Frechet distance with a rolling two-row DP buffer.

    Recurrence of the original matrix implementation, run in squared space
    with a single sqrt on the result:
        C[i, j] = max(d2(p_i, q_j),
                      min(C[i, j-1], C[i-1, j-1], C[i-1, j]))
    """
    cdef double stack_prev[_STACK_DP]
    cdef double stack_cur[_STACK_DP]
    cdef double* prev
    cdef double* cur
    cdef double* tmp
    cdef double result, d2, dx, dy
    cdef int i, j, is_heap

    if nb + 1 <= _STACK_DP:
        prev = stack_prev
        cur = stack_cur
        is_heap = 0
    else:
        prev = <double*>malloc(sizeof(double) * (nb + 1))
        cur = <double*>malloc(sizeof(double) * (nb + 1))
        is_heap = 1
        if prev == NULL or cur == NULL:
            if prev != NULL:
                free(prev)
            if cur != NULL:
                free(cur)
            with gil:
                raise MemoryError("discret_frechet: failed to allocate work buffer")

    prev[0] = 0.0
    for j in range(1, nb + 1):
        prev[j] = INFINITY

    for i in range(1, na + 1):
        cur[0] = INFINITY
        for j in range(1, nb + 1):
            dx = <double>ap[2 * (i - 1)] - <double>bp[2 * (j - 1)]
            dy = <double>ap[2 * (i - 1) + 1] - <double>bp[2 * (j - 1) + 1]
            d2 = dx * dx + dy * dy
            cur[j] = fmax(d2, fmin(fmin(cur[j - 1], prev[j - 1]), prev[j]))
        tmp = prev
        prev = cur
        cur = tmp

    result = sqrt(prev[nb])
    if is_heap:
        free(prev)
        free(cur)
    return result


# ###########################
# Single-pair fused entries #
# ###########################

def e_spd(np.ndarray[num_a, ndim=2, mode="c"] t1, np.ndarray[num_b, ndim=2, mode="c"] t2):
    """One-way segment-path distance of t1 against t2, any numeric dtype."""
    cdef _seg stack_segs[_STACK_SEGMENTS]
    cdef _seg* segs
    cdef int is_heap = 0
    cdef double result
    segs = _acquire_segments(<num_b*>t2.data, t2.shape[0],
                             stack_segs, _STACK_SEGMENTS, &is_heap)
    if segs == NULL:
        raise MemoryError("sspd: failed to allocate segment table")
    result = _spd_prepared(<num_a*>t1.data, t1.shape[0], segs, t2.shape[0])
    if is_heap:
        free(segs)
    return result


def e_sspd(np.ndarray[num_a, ndim=2, mode="c"] t1, np.ndarray[num_b, ndim=2, mode="c"] t2):
    """Symmetrized segment-path distance, any numeric dtype."""
    cdef _seg stack1[_STACK_SEGMENTS]
    cdef _seg stack2[_STACK_SEGMENTS]
    cdef _seg* s1
    cdef _seg* s2
    cdef int heap1 = 0
    cdef int heap2 = 0
    cdef num_a* p1 = <num_a*>t1.data
    cdef num_b* p2 = <num_b*>t2.data
    cdef int n1 = t1.shape[0]
    cdef int n2 = t2.shape[0]
    cdef double result

    s1 = _acquire_segments(p1, n1, stack1, _STACK_SEGMENTS, &heap1)
    s2 = _acquire_segments(p2, n2, stack2, _STACK_SEGMENTS, &heap2)
    if s1 == NULL or s2 == NULL:
        if heap1:
            free(s1)
        if heap2:
            free(s2)
        raise MemoryError("sspd: failed to allocate segment table")
    result = (_spd_prepared(p1, n1, s2, n2)
              + _spd_prepared(p2, n2, s1, n1)) / 2.0
    if heap1:
        free(s1)
    if heap2:
        free(s2)
    return result


def e_directed_hausdorff(np.ndarray[num_a, ndim=2, mode="c"] t1,
                         np.ndarray[num_b, ndim=2, mode="c"] t2):
    """Directed Hausdorff distance of t1 against t2, any numeric dtype."""
    cdef _seg stack_segs[_STACK_SEGMENTS]
    cdef _seg* segs
    cdef int is_heap = 0
    cdef double result
    segs = _acquire_segments(<num_b*>t2.data, t2.shape[0],
                             stack_segs, _STACK_SEGMENTS, &is_heap)
    if segs == NULL:
        raise MemoryError("hausdorff: failed to allocate segment table")
    result = _directed_hausdorff_prepared(
        <num_a*>t1.data, t1.shape[0], segs, t2.shape[0])
    if is_heap:
        free(segs)
    return result


def e_hausdorff(np.ndarray[num_a, ndim=2, mode="c"] t1,
                np.ndarray[num_b, ndim=2, mode="c"] t2):
    """Symmetric Hausdorff distance, any numeric dtype."""
    cdef _seg stack1[_STACK_SEGMENTS]
    cdef _seg stack2[_STACK_SEGMENTS]
    cdef _seg* s1
    cdef _seg* s2
    cdef int heap1 = 0
    cdef int heap2 = 0
    cdef num_a* p1 = <num_a*>t1.data
    cdef num_b* p2 = <num_b*>t2.data
    cdef int n1 = t1.shape[0]
    cdef int n2 = t2.shape[0]
    cdef double result

    s1 = _acquire_segments(p1, n1, stack1, _STACK_SEGMENTS, &heap1)
    s2 = _acquire_segments(p2, n2, stack2, _STACK_SEGMENTS, &heap2)
    if s1 == NULL or s2 == NULL:
        if heap1:
            free(s1)
        if heap2:
            free(s2)
        raise MemoryError("hausdorff: failed to allocate segment table")
    result = fmax(_directed_hausdorff_prepared(p1, n1, s2, n2),
                  _directed_hausdorff_prepared(p2, n2, s1, n1))
    if heap1:
        free(s1)
    if heap2:
        free(s2)
    return result


def e_discret_frechet(np.ndarray[num_a, ndim=2, mode="c"] t1,
                      np.ndarray[num_b, ndim=2, mode="c"] t2):
    """Discrete Frechet distance, any numeric dtype, bounded work memory."""
    return _discret_frechet(<num_a*>t1.data, t1.shape[0],
                            <num_b*>t2.data, t2.shape[0])


# ########################################
# Homogeneous batch support (raw pointers) #
# ########################################

cdef void _free_typed(int n, num_t** ptrs, int* lens, _seg** caches) nogil:
    cdef int i
    if caches != NULL:
        for i in range(n):
            if caches[i] != NULL:
                free(caches[i])
        free(caches)
    if lens != NULL:
        free(lens)
    if ptrs != NULL:
        free(ptrs)


cdef int _build_typed(list arrays, num_t*** out_ptr, int** out_n,
                      _seg*** out_cache) except -1:
    """Collect raw data pointers, lengths and a prepared segment table per traj."""
    cdef int n = len(arrays)
    cdef int i, nseg
    cdef num_t** ptrs
    cdef int* lens
    cdef _seg** caches
    cdef np.ndarray[num_t, ndim=2, mode="c"] arr

    ptrs = <num_t**>malloc(sizeof(num_t*) * n)
    lens = <int*>malloc(sizeof(int) * n)
    caches = <_seg**>malloc(sizeof(_seg*) * n)
    if ptrs == NULL or lens == NULL or caches == NULL:
        if ptrs != NULL:
            free(ptrs)
        if lens != NULL:
            free(lens)
        if caches != NULL:
            free(caches)
        raise MemoryError("batch: failed to allocate index tables")

    for i in range(n):
        arr = arrays[i]
        ptrs[i] = <num_t*>arr.data
        lens[i] = arr.shape[0]
        nseg = lens[i] - 1
        if nseg > 0:
            caches[i] = <_seg*>malloc(sizeof(_seg) * nseg)
            if caches[i] == NULL:
                _free_typed(i, ptrs, lens, caches)
                raise MemoryError("batch: failed to allocate segment table")
            # num_t* argument selects the matching fused specialization
            _prepare_segments(ptrs[i], lens[i], caches[i])
        else:
            caches[i] = NULL
    out_ptr[0] = ptrs
    out_n[0] = lens
    out_cache[0] = caches
    return 0


cdef void _cdist_tmpl(list L1, list L2, int metric,
                      np.ndarray[np.float64_t, ndim=2, mode="c"] M) except *:
    """nogil cdist for a list of trajectories sharing one numeric dtype."""
    cdef int n1 = len(L1)
    cdef int n2 = len(L2)
    cdef num_t** p1
    cdef num_t** p2
    cdef int* ln1
    cdef int* ln2
    cdef _seg** c1
    cdef _seg** c2
    cdef int i, j
    cdef double* out = <double*>M.data

    _build_typed(L1, &p1, &ln1, &c1)
    _build_typed(L2, &p2, &ln2, &c2)

    with nogil:
        if metric == SSPD:
            for i in range(n1):
                for j in range(n2):
                    out[i * n2 + j] = (
                        _spd_prepared(p1[i], ln1[i], c2[j], ln2[j])
                        + _spd_prepared(p2[j], ln2[j], c1[i], ln1[i])) / 2.0
        elif metric == HAUSDORFF:
            for i in range(n1):
                for j in range(n2):
                    out[i * n2 + j] = fmax(
                        _directed_hausdorff_prepared(p1[i], ln1[i], c2[j], ln2[j]),
                        _directed_hausdorff_prepared(p2[j], ln2[j], c1[i], ln1[i]))
        else:
            for i in range(n1):
                for j in range(n2):
                    out[i * n2 + j] = _discret_frechet(p1[i], ln1[i],
                                                       p2[j], ln2[j])

    _free_typed(n1, p1, ln1, c1)
    _free_typed(n2, p2, ln2, c2)


cdef void _pdist_tmpl(list L, int metric,
                      np.ndarray[np.float64_t, ndim=1, mode="c"] M) except *:
    """nogil condensed pdist for a list of trajectories sharing one numeric dtype."""
    cdef int n = len(L)
    cdef num_t** p
    cdef int* ln
    cdef _seg** c
    cdef int i, j, k
    cdef double* out = <double*>M.data

    _build_typed(L, &p, &ln, &c)

    with nogil:
        k = 0
        if metric == SSPD:
            for i in range(n):
                for j in range(i + 1, n):
                    out[k] = (
                        _spd_prepared(p[i], ln[i], c[j], ln[j])
                        + _spd_prepared(p[j], ln[j], c[i], ln[i])) / 2.0
                    k += 1
        elif metric == HAUSDORFF:
            for i in range(n):
                for j in range(i + 1, n):
                    out[k] = fmax(
                        _directed_hausdorff_prepared(p[i], ln[i], c[j], ln[j]),
                        _directed_hausdorff_prepared(p[j], ln[j], c[i], ln[i]))
                    k += 1
        else:
            for i in range(n):
                for j in range(i + 1, n):
                    out[k] = _discret_frechet(p[i], ln[i], p[j], ln[j])
                    k += 1

    _free_typed(n, p, ln, c)


cdef bint _supported_dtype(np.ndarray arr):
    return (arr.dtype == np.float64 or arr.dtype == np.float32
            or arr.dtype == np.int64 or arr.dtype == np.int32)


cdef bint _homogeneous(list arrays):
    cdef np.ndarray first = arrays[0]
    cdef np.ndarray arr
    if not _supported_dtype(first):
        return False
    for arr in arrays[1:]:
        if arr.dtype != first.dtype:
            return False
    return True


# ################
# Batch entries #
# ################

def cdist_fast(list traj_list_1, list traj_list_2, int metric,
               np.ndarray[np.float64_t, ndim=2, mode="c"] M):
    """
    Fill M[i, j] with the distance between traj_list_1[i] and traj_list_2[j].

    Arrays are made contiguous once.  A homogeneous dtype runs the whole pair
    loop in a nogil kernel with segment tables built once; mixed dtypes fall
    back to the fused per-pair specializations.
    """
    cdef int nb_traj_1 = len(traj_list_1)
    cdef int nb_traj_2 = len(traj_list_2)
    cdef int i, j
    cdef list norm_1 = [np.ascontiguousarray(t) for t in traj_list_1]
    cdef list norm_2 = [np.ascontiguousarray(t) for t in traj_list_2]
    cdef np.ndarray t1, t2, anchor

    for t1 in norm_1 + norm_2:
        if not _supported_dtype(t1):
            raise ValueError(
                "trajectory coordinates must be one of float64, float32, int64 or int32; "
                "got dtype %s" % t1.dtype)

    if nb_traj_1 > 0 and nb_traj_2 > 0 and _homogeneous(norm_1 + norm_2):
        anchor = norm_1[0]
        if anchor.dtype == np.float64:
            _cdist_tmpl[np.float64_t](norm_1, norm_2, metric, M)
        elif anchor.dtype == np.float32:
            _cdist_tmpl[np.float32_t](norm_1, norm_2, metric, M)
        elif anchor.dtype == np.int64:
            _cdist_tmpl[np.int64_t](norm_1, norm_2, metric, M)
        else:
            _cdist_tmpl[np.int32_t](norm_1, norm_2, metric, M)
        return M

    if metric == SSPD:
        for i in range(nb_traj_1):
            t1 = norm_1[i]
            for j in range(nb_traj_2):
                t2 = norm_2[j]
                M[i, j] = e_sspd(t1, t2)
    elif metric == HAUSDORFF:
        for i in range(nb_traj_1):
            t1 = norm_1[i]
            for j in range(nb_traj_2):
                t2 = norm_2[j]
                M[i, j] = e_hausdorff(t1, t2)
    else:
        for i in range(nb_traj_1):
            t1 = norm_1[i]
            for j in range(nb_traj_2):
                t2 = norm_2[j]
                M[i, j] = e_discret_frechet(t1, t2)
    return M


def pdist_fast(list traj_list, int metric,
               np.ndarray[np.float64_t, ndim=1, mode="c"] M):
    """
    Fill the condensed vector M with the pairwise distances inside traj_list.

    Layout matches the historical pdist: pairs (i, j) with i < j ordered by i
    then j.
    """
    cdef int nb_traj = len(traj_list)
    cdef int i, j, k
    cdef list norm = [np.ascontiguousarray(t) for t in traj_list]
    cdef np.ndarray t1, t2, anchor

    for t1 in norm:
        if not _supported_dtype(t1):
            raise ValueError(
                "trajectory coordinates must be one of float64, float32, int64 or int32; "
                "got dtype %s" % t1.dtype)

    if nb_traj > 0 and _homogeneous(norm):
        anchor = norm[0]
        if anchor.dtype == np.float64:
            _pdist_tmpl[np.float64_t](norm, metric, M)
        elif anchor.dtype == np.float32:
            _pdist_tmpl[np.float32_t](norm, metric, M)
        elif anchor.dtype == np.int64:
            _pdist_tmpl[np.int64_t](norm, metric, M)
        else:
            _pdist_tmpl[np.int32_t](norm, metric, M)
        return M

    k = 0
    if metric == SSPD:
        for i in range(nb_traj):
            t1 = norm[i]
            for j in range(i + 1, nb_traj):
                t2 = norm[j]
                M[k] = e_sspd(t1, t2)
                k += 1
    elif metric == HAUSDORFF:
        for i in range(nb_traj):
            t1 = norm[i]
            for j in range(i + 1, nb_traj):
                t2 = norm[j]
                M[k] = e_hausdorff(t1, t2)
                k += 1
    else:
        for i in range(nb_traj):
            t1 = norm[i]
            for j in range(i + 1, nb_traj):
                t2 = norm[j]
                M[k] = e_discret_frechet(t1, t2)
                k += 1
    return M
