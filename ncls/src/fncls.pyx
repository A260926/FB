cimport cython
from libc.stdint cimport int64_t
from libc.stdlib cimport malloc, free

cimport ncls.src.cfncls as cn
cimport ncls.src.cncls as cn

import numpy as np


cdef inline int int_max(int a, int b): return a if a >= b else b
cdef inline int int_min(int a, int b): return a if a <= b else b
# import ctypes as c

try:
    dummy = profile
except:
    profile = lambda x: x


cdef class FNCLS:

    cdef cn.SublistHeader *subheader
    cdef cn.IntervalMap *im
    cdef int n, ntop
    cdef int nlists
    # Sorted copies of the stored endpoints, split into non-degenerate
    # intervals and zero-length points.  See NCLS64 for details.
    cdef double[::1] sorted_starts
    cdef double[::1] sorted_ends
    cdef double[::1] sorted_points
    cdef bint sorted_valid

    # build NCLS from array of starts, ends, values
    @cython.boundscheck(False)
    @cython.wraparound(False)
    @cython.initializedcheck(False)
    def __cinit__(self, const double [:] starts=None, const double [:] ends=None, const int64_t [:] ids=None):

        if None in (starts, ends, ids):
            return

        if len(starts) == 0 or len(ends) == 0 or len(ids) == 0:
            return

        cdef int i
        cdef length = len(starts)
        self.close() # DUMP OUR EXISTING MEMORY
        self.n = len(starts)
        self.im = cn.interval_map_alloc(self.n)
        if self.im == NULL:
            raise MemoryError('unable to allocate IntervalMap[%d]' % self.n)
        i = 0
        for i in range(length):
            self.im[i].start = starts[i]
            self.im[i].end = ends[i]
            self.im[i].target_id = <long> ids[i]
            self.im[i].sublist = -1

        self.subheader = cn.build_nested_list(self.im, self.n, &(self.ntop), &(self.nlists))

        cdef int m = 0
        cdef int npoints = 0
        cdef double [::1] st = np.empty(self.n, dtype=np.double)
        cdef double [::1] en = np.empty(self.n, dtype=np.double)
        cdef double [::1] pts = np.empty(self.n, dtype=np.double)
        for i in range(self.n):
            if self.im[i].start > self.im[i].end:
                return
            if self.im[i].start < self.im[i].end:
                st[m] = self.im[i].start
                en[m] = self.im[i].end
                m += 1
            else:
                pts[npoints] = self.im[i].start
                npoints += 1
        self.sorted_starts = np.sort(st[:m])
        self.sorted_ends = np.sort(en[:m])
        self.sorted_points = np.sort(pts[:npoints])
        self.sorted_valid = True

    @cython.boundscheck(False)
    @cython.wraparound(False)
    @cython.initializedcheck(False)
    cpdef all_overlaps_both(self, const double [:] starts, const double [:] ends, const int64_t [:] indexes):

        if not self.im: # if empty
            return [], []

        cdef Py_ssize_t length = len(starts)
        cdef Py_ssize_t q = 0
        cdef double qs, qe
        cdef int64_t nfound
        cdef int64_t total = 0
        cdef int64_t running = 0
        cdef int64_t written = 0
        cdef bint have_sorted = self.sorted_valid
        cdef int sorted_n = self.sorted_starts.shape[0]
        cdef int npoints = self.sorted_points.shape[0]
        cdef const double[::1] sorted_starts = self.sorted_starts
        cdef const double[::1] sorted_ends = self.sorted_ends
        cdef const double[::1] sorted_points = self.sorted_points
        cdef int64_t [:] counts
        cdef int64_t [:] starts_off
        cdef int64_t [:] order
        cdef int64_t [:] out_other
        cdef int64_t *other_ptr = NULL
        cdef int *stack_i = NULL
        cdef int *stack_n = NULL
        cdef int stack_capacity = 0

        # Pass 1: exact hit count per query.
        counts_arr = np.empty(length, dtype=np.int64)
        counts = counts_arr
        try:
            for q in range(length):
                qs = starts[q]
                qe = ends[q]
                # Mirror the orientation flip find_intervals() applies.
                if qs < 0:
                    qs, qe = -qe, -qs
                if have_sorted and qs <= qe:
                    counts[q] = cn.count_overlaps_sorted(&sorted_starts[0],
                                                         &sorted_ends[0], sorted_n,
                                                         &sorted_points[0], npoints,
                                                         qs, qe)
                else:
                    nfound = cn.scan_query_overlaps(self.im, self.ntop, self.subheader,
                                                    self.nlists, starts[q], ends[q], 0,
                                                    NULL, NULL, 0,
                                                    &stack_i, &stack_n, &stack_capacity)
                    if nfound < 0:
                        raise MemoryError('unable to allocate interval stack')
                    counts[q] = nfound
        finally:
            if stack_i != NULL:
                free(stack_i)
                stack_i = NULL
            if stack_n != NULL:
                free(stack_n)
                stack_n = NULL
            stack_capacity = 0

        for q in range(length):
            total += counts[q]

        # The query-id column is each query's id repeated by its hit count.
        out_ids_arr = np.repeat(indexes, counts_arr)
        out_other_arr = np.empty(total, dtype=np.int64)

        if length > 0 and total > 0:
            out_other = out_other_arr
            other_ptr = &out_other[0]

            # Prefix sums give every query its slice of the output.
            starts_off_arr = np.empty(length, dtype=np.int64)
            starts_off = starts_off_arr
            running = 0
            for q in range(length):
                starts_off[q] = running
                running += counts[q]

            # Visit queries in reflected-start order.
            reflected = np.where(np.asarray(starts) < 0, -np.asarray(ends),
                                 np.asarray(starts))
            order_arr = np.argsort(reflected, kind="stable").astype(np.int64)
            order = order_arr

            # Pass 2: fill the subject-id column, streaming through the
            # nested list in start order.
            try:
                written = cn.scan_overlaps_ordered(
                    self.im, self.ntop, self.subheader, self.nlists,
                    &starts[0], &ends[0], &indexes[0],
                    &starts_off[0], &order[0], length,
                    NULL, other_ptr, &stack_i, &stack_n, &stack_capacity)
                if written < 0:
                    raise MemoryError('unable to allocate interval stack')
                if written != total:
                    raise RuntimeError('overlap count and fill disagreed')
            finally:
                if stack_i != NULL:
                    free(stack_i)
                if stack_n != NULL:
                    free(stack_n)

        return out_ids_arr, out_other_arr


    def __len__(self):
        return self.n

    def __str__(self):

        contents = ["Number intervals:", self.n, "Number of intervals in main list:", self.ntop, "Number of intervals with subintervals:", self.nlists, "Percentage in top-level interval", self.ntop/float(self.n)]
        return "NCLS64\n------\n" + "\n".join(str(c) for c in contents)

    def __dealloc__(self):
        'remember: dealloc cannot call other methods!'
        if self.subheader:
            cn.free(self.subheader)
        if self.im:
            cn.free(self.im)

    def close(self):
        if self.subheader:
            cn.free(self.subheader)
        if self.im:
            cn.free(self.im)
            self.subheader = NULL
            self.im = NULL

        return None
