# import numpy as cnp
import sys

cimport cython
from libc.stdint cimport int64_t
from libc.stdlib cimport malloc, free

cimport ncls.src.cncls as cn

import numpy as np


cdef inline int int_max(int a, int b): return a if a >= b else b
cdef inline int int_min(int a, int b): return a if a <= b else b
# import ctypes as c

try:
    dummy = profile
except:
    profile = lambda x: x

cdef class NCLS64:

    cdef cn.SublistHeader *subheader
    cdef cn.IntervalMap *im
    cdef int n, ntop
    cdef int nlists
    # Sorted copies of the stored endpoints, split into non-degenerate
    # intervals (start < end) and zero-length points, after
    # build_nested_list's reorientation.  Used for O(log n) exact overlap
    # counting; invalidated if the index contains an inverted interval, in
    # which case counting falls back to a list walk.
    cdef int64_t[::1] sorted_starts
    cdef int64_t[::1] sorted_ends
    cdef int64_t[::1] sorted_points
    cdef bint sorted_valid

    # build NCLS from array of starts, ends, values
    @cython.boundscheck(False)
    @cython.wraparound(False)
    @cython.initializedcheck(False)
    def __cinit__(self, const int64_t [:] starts=None, const int64_t [:] ends=None, const int64_t [:] ids=None):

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

        # Snapshot the stored endpoints for the batch-count fast path, split
        # into non-degenerate intervals and zero-length points.  The formula
        # behind it is exact as long as every stored interval is well formed
        # (start <= end); if any is inverted the sorted arrays are left empty
        # and counting falls back to walking the list.
        cdef int m = 0
        cdef int npoints = 0
        cdef int64_t [::1] st = np.empty(self.n, dtype=np.int64)
        cdef int64_t [::1] en = np.empty(self.n, dtype=np.int64)
        cdef int64_t [::1] pts = np.empty(self.n, dtype=np.int64)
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
        # Allocate at least one element so the C helpers can always take a
        # valid base pointer; their length argument decides how much is read.
        self.sorted_starts = np.sort(st[:m])
        self.sorted_ends = np.sort(en[:m])
        self.sorted_points = np.sort(pts[:npoints])
        self.sorted_valid = True

    def intervals(self, take=None):
        intervals = []

        cdef int i = 0
        cdef int _take = int(take) if not take is None else len(self)
        if not self.im: # if empty
            return []

        for i in range(_take):
            intervals.append((self.im[i].start, self.im[i].end, self.im[i].target_id))

        return intervals


    @cython.boundscheck(False)
    @cython.wraparound(False)
    @cython.initializedcheck(False)
    cdef _count_overlaps(self, const int64_t [:] starts, const int64_t [:] ends,
                         int64_t [:] counts):

        cdef Py_ssize_t q = 0
        cdef Py_ssize_t length = len(starts)
        cdef int64_t qs, qe, nfound
        cdef int *stack_i = NULL
        cdef int *stack_n = NULL
        cdef int stack_capacity = 0
        cdef bint have_sorted = self.sorted_valid
        cdef int sorted_n = self.sorted_starts.shape[0]
        cdef int npoints = self.sorted_points.shape[0]
        cdef const int64_t[::1] sorted_starts = self.sorted_starts
        cdef const int64_t[::1] sorted_ends = self.sorted_ends
        cdef const int64_t[::1] sorted_points = self.sorted_points

        try:
            for q in range(length):
                qs = starts[q]
                qe = ends[q]
                # Mirror the orientation flip find_intervals() applies.
                if qs < 0:
                    qs, qe = -qe, -qs
                if have_sorted and qs <= qe:
                    counts[q] = cn.count_overlaps_sorted(&sorted_starts[0],
                                                         &sorted_ends[0],
                                                         sorted_n,
                                                         &sorted_points[0],
                                                         npoints, qs, qe)
                else:
                    # Inverted or oddly oriented query: walk the list, which
                    # reproduces find_intervals()'s predicate exactly.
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


    cpdef all_overlaps_both(self, starts, ends, indexes):

        if not self.im: # if empty
            return [], []

        starts = np.ascontiguousarray(starts, dtype=np.int64)
        ends = np.ascontiguousarray(ends, dtype=np.int64)
        indexes = np.ascontiguousarray(indexes, dtype=np.int64)

        cdef Py_ssize_t length = len(starts)
        cdef Py_ssize_t q = 0
        cdef Py_ssize_t k = 0
        cdef int64_t total = 0
        cdef int64_t running = 0
        cdef int64_t written = 0
        cdef int64_t [:] counts
        cdef int64_t [:] starts_off
        cdef int64_t [:] order
        cdef int64_t [:] mv_starts = starts
        cdef int64_t [:] mv_ends = ends
        cdef int64_t [:] mv_indexes = indexes
        cdef int64_t [:] out_other
        cdef int64_t *other_ptr = NULL
        cdef int *stack_i = NULL
        cdef int *stack_n = NULL
        cdef int stack_capacity = 0

        # Pass 1: exact hit count per query.  This mirrors the predicate of
        # find_overlap() so the batch result has the same pairs, in the same
        # per-query order.
        counts_arr = np.empty(length, dtype=np.int64)
        counts = counts_arr
        self._count_overlaps(starts, ends, counts)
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

            # Visit queries in reflected-start order: negative-start queries
            # are reflected by find_intervals(), so sort on that orientation.
            reflected = np.where(np.asarray(starts) < 0, -np.asarray(ends),
                                 np.asarray(starts))
            order_arr = np.argsort(reflected, kind="stable").astype(np.int64)
            order = order_arr

            # Pass 2: fill the subject-id column, streaming through the
            # nested list in start order.
            try:
                written = cn.scan_overlaps_ordered(
                    self.im, self.ntop, self.subheader, self.nlists,
                    &mv_starts[0], &mv_ends[0], &mv_indexes[0],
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


    @cython.boundscheck(False)
    @cython.wraparound(False)
    @cython.initializedcheck(False)
    cpdef last_overlap_both(self, const int64_t [:] starts, const int64_t [:] ends, const int64_t [:] indexes):

        cdef int i = 0
        cdef int nhit = 0
        cdef int length = len(starts)
        cdef int loop_counter = 0
        cdef int nfound = 0
        cdef int max_end = -1
        cdef int spent = 0

        output_arr = np.zeros(length, dtype=np.int64)
        output_arr_other = np.zeros(length, dtype=np.int64)
        cdef int64_t [::1] output
        cdef int64_t [::1] output_other

        output = output_arr
        output_other = output_arr_other

        cdef cn.IntervalIterator *it
        cdef cn.IntervalIterator *it_alloc

        cdef cn.IntervalMap im_buf[1024]
        if not self.im: # if empty
            return [], []

        it_alloc = cn.interval_iterator_alloc()
        it = it_alloc
        for loop_counter in range(length):
            max_end = -1
            spent = 0
            while not spent:
                i = 0
                cn.find_intervals(it, starts[loop_counter], ends[loop_counter], self.im, self.ntop,
                                self.subheader, self.nlists, im_buf, 1024,
                                &(nhit), &(it)) # GET NEXT BUFFER CHUNK
                if nhit:
                    while i < nhit:
                        if im_buf[i].end >= max_end:
                            # print("max_end", im_buf[i].end)
                            output[nfound] = indexes[loop_counter]
                            output_other[nfound] = im_buf[i].target_id
                            max_end = im_buf[i].end

                        i += 1

                    nfound += 1

                if nhit < 1024:
                    spent = 1

            cn.reset_interval_iterator(it_alloc)
            it = it_alloc

        cn.free_interval_iterator(it_alloc)

        return output_arr[:nfound], output_arr_other[:nfound]


    @cython.boundscheck(False)
    @cython.wraparound(False)
    @cython.initializedcheck(False)
    cpdef k_overlaps_both(self, const int64_t [:] starts, const int64_t [:] ends, const int64_t [:] indexes, int k):

        cdef int i = 0
        cdef int nhit = 0
        cdef int length = len(starts)
        cdef int loop_counter = 0
        cdef int nfound = 0
        cdef int spent = 0

        output_arr = np.zeros(length, dtype=np.int64)
        output_arr_other = np.zeros(length, dtype=np.int64)
        cdef int64_t [::1] output
        cdef int64_t [::1] output_other

        output = output_arr
        output_other = output_arr_other

        cdef cn.IntervalIterator *it
        cdef cn.IntervalIterator *it_alloc

        cdef cn.IntervalMap im_buf[1024]
        if not self.im: # if empty
            return [], []

        it_alloc = cn.interval_iterator_alloc()
        it = it_alloc
        for loop_counter in range(length):

            # remember first pointer for dealloc
            spent = 0
            while not spent:
                i = 0
                cn.find_intervals(it, starts[loop_counter], ends[loop_counter], self.im, self.ntop,
                                self.subheader, self.nlists, im_buf, 1024,
                                &(nhit), &(it)) # GET NEXT BUFFER CHUNK

                if nfound + nhit >= length:

                    length = (length + nhit) * 2
                    output_arr = np.resize(output_arr, length)
                    output_arr_other = np.resize(output_arr_other, length)
                    output = output_arr
                    output_other = output_arr_other

                if k < nhit:
                    nhit = k

                while i < nhit:

                    output[nfound] = indexes[loop_counter]
                    output_other[nfound] = im_buf[i].target_id

                    nfound += 1
                    i += 1

                if nhit < 1024:
                    spent = 1

            cn.reset_interval_iterator(it_alloc)
            it = it_alloc

        cn.free_interval_iterator(it_alloc)

        return output_arr[:nfound], output_arr_other[:nfound]

    @cython.boundscheck(False)
    @cython.wraparound(False)
    @cython.initializedcheck(False)
    cpdef all_overlaps_self(self, const int64_t [:] starts, const int64_t [:] ends, const int64_t [:] indexes):

        cdef int i
        cdef int nhit = 0
        cdef int length = len(starts)
        cdef int loop_counter = 0
        cdef int nfound = 0
        cdef int spent = 0

        output_arr = np.zeros(length, dtype=np.int64)
        cdef int64_t [::1] output

        output = output_arr

        cdef cn.IntervalIterator *it
        cdef cn.IntervalIterator *it_alloc

        cdef cn.IntervalMap im_buf[1024]
        if not self.im: # if empty
            return [], []

        it_alloc = cn.interval_iterator_alloc()
        it = it_alloc
        for loop_counter in range(length):

            # remember first pointer for dealloc

            spent = 0
            while not spent:
                i = 0
                cn.find_intervals(it, starts[loop_counter], ends[loop_counter], self.im, self.ntop,
                                self.subheader, self.nlists, im_buf, 1024,
                                &(nhit), &(it)) # GET NEXT BUFFER CHUNK

                if nfound + nhit >= length:

                    length = (length + nhit) * 2
                    output_arr = np.resize(output_arr, length)
                    output = output_arr

                for i in range(nhit):

                    output[nfound] = indexes[loop_counter]

                    nfound += 1

                if nhit < 1024:
                    spent = 1

            cn.reset_interval_iterator(it_alloc)
            it = it_alloc

        cn.free_interval_iterator(it_alloc)

        return output_arr[:nfound]


    @cython.boundscheck(False)
    @cython.wraparound(False)
    @cython.initializedcheck(False)
    cpdef coverage(self, const int64_t [:] starts, const int64_t [:] ends, const int64_t [:] indexes):

        # assumes the ncls to not contain any overlapping intervals

        cdef int i = 0
        cdef int64_t start = 0
        cdef int64_t end = 0
        cdef int other_start = 0
        cdef int other_end = 0
        cdef int nhit = 0
        cdef int length = len(starts)
        cdef int loop_counter = 0
        cdef int nfound = 0
        cdef int spent = 0

        output_arr_length = np.zeros(length, dtype=np.int64)
        cdef int64_t [::1] output_length

        output_length = output_arr_length

        cdef cn.IntervalIterator *it
        cdef cn.IntervalIterator *it_alloc

        cdef cn.IntervalMap im_buf[1024]
        if not self.im: # if empty
            return [], []

        it_alloc = cn.interval_iterator_alloc()
        it = it_alloc
        for loop_counter in range(length):

            start = starts[loop_counter]
            end = ends[loop_counter]
            # remember first pointer for dealloc
            spent = 0
            while not spent:
                i = 0
                cn.find_intervals(it, starts[loop_counter], ends[loop_counter], self.im, self.ntop,
                                self.subheader, self.nlists, im_buf, 1024,
                                &(nhit), &(it)) # GET NEXT BUFFER CHUNK

                while i < nhit:
                    output_length[loop_counter] += int_min(im_buf[i].end, end) - int_max(im_buf[i].start, start)
                    i += 1

                if nhit < 1024:
                    spent = 1

            cn.reset_interval_iterator(it_alloc)
            it = it_alloc

        cn.free_interval_iterator(it_alloc)

        return output_arr_length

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

    def find_overlap(self, int64_t start, int64_t end):
        if not self.im: # RAISE EXCEPTION IF NO DATA
            return []

        return NCLSIterator(start, end, self)


    cpdef has_overlap(self, int64_t start, int64_t end):
        cdef int nhit = 0

        cdef cn.IntervalIterator *it
        cdef cn.IntervalMap im_buf[1024]
        if not self.im: # if empty
            return 0

        it = cn.interval_iterator_alloc()

        while it:
            cn.find_intervals(it, start, end, self.im, self.ntop,
                              self.subheader, self.nlists, im_buf, 1024,
                              &(nhit), &(it)) # GET NEXT BUFFER CHUNK

            if nhit > 0:
                cn.free_interval_iterator(it)
                return True

        cn.free_interval_iterator(it)

        return False



    @cython.boundscheck(False)
    @cython.wraparound(False)
    @cython.initializedcheck(False)
    cpdef set_difference_helper(self, const int64_t [:] starts, const int64_t [:] ends, const int64_t [:] indexes,
                                const int64_t [:] nhits):

        cdef int i
        cdef int nhit = 0
        cdef int nfound = 0
        cdef int64_t nstart = 0
        cdef int64_t nend = 0
        cdef int length = len(starts)
        cdef int loop_counter = 0
        cdef int overlap_type_nb = 0
        cdef int na = -1
        cdef int spent = 0


        output_arr = np.zeros(length, dtype=np.int64)
        output_arr_start = np.zeros(length, dtype=np.int64)
        output_arr_end = np.zeros(length, dtype=np.int64)
        cdef int64_t [::1] output
        cdef int64_t [::1] output_start
        cdef int64_t [::1] output_end

        output = output_arr
        output_start = output_arr_start
        output_end = output_arr_end

        cdef cn.IntervalIterator *it
        cdef cn.IntervalIterator *it_alloc
        cdef cn.IntervalMap im_buf[1024]
        if not self.im: # if empty
            return [], [], []

        it_alloc = cn.interval_iterator_alloc()
        it = it_alloc
        for loop_counter in range(length):

            nhit = nhits[loop_counter]
            nstart = starts[loop_counter]
            nend = ends[loop_counter]

            while nhit > 0:
                i = 0
                cn.find_intervals(it, starts[loop_counter], ends[loop_counter], self.im, self.ntop,
                                self.subheader, self.nlists, im_buf, 1024,
                                &(na), &(it)) # GET NEXT BUFFER CHUNK

                if nfound + nhit >= length:
                    length = (length + nhit) * 2
                    output_arr = np.resize(output_arr, length)
                    output_arr_start = np.resize(output_arr_start, length)
                    output = output_arr
                    output_start = output_arr_start
                    output_arr_end = np.resize(output_arr_end, length)
                    output_end = output_arr_end

                # B covers whole of A; ignore
                if nhit == 1 and starts[loop_counter] > im_buf[i].start and ends[loop_counter] < im_buf[i].end:
                    # print("ignore me!")
                    output_start[nfound] = -1
                    output_end[nfound] = -1
                    output[nfound] = indexes[loop_counter]
                    i = nhit
                    nfound += 1
                    break

                max_i = 1024 if nhit > 1024 else nhit

                while i < max_i:
                    # in case the start contributes nothing
                    if nstart < im_buf[i].start:
                        output[nfound] = indexes[loop_counter]
                        output_start[nfound] = nstart
                        output_end[nfound] = im_buf[i].start
                        nfound += 1
                    nstart = im_buf[i].end

                    i += 1

                nhit = nhit - 1024

                if nhit <= 0:
                    i = i - 1
                    if im_buf[i].start <= nstart and im_buf[i].end >= ends[loop_counter]:
                        # print("im_buf[i].start <= nstart and im_buf[i].end >= ends[loop_counter]")
                        #print("we are here " * 10)

                        output_start[nfound] = -1
                        output_end[nfound] = -1
                        output[nfound] = <long> indexes[loop_counter]
                        nfound += 1
                    else:
                        if im_buf[i].start > nstart:
                            output[nfound] = indexes[loop_counter]
                            output_start[nfound] = nstart
                            output_end[nfound] = im_buf[i].start
                            nfound += 1

                        if im_buf[i].end < ends[loop_counter]:
                            output[nfound] = indexes[loop_counter]
                            output_start[nfound] = im_buf[i].end
                            output_end[nfound] = ends[loop_counter]
                            nfound += 1

            cn.reset_interval_iterator(it_alloc)
            it = it_alloc

        cn.free_interval_iterator(it_alloc)

        return output_arr[:nfound], output_arr_start[:nfound], output_arr_end[:nfound]


    # this one is actually slower!!!!
    @cython.boundscheck(False)
    @cython.wraparound(False)
    @cython.initializedcheck(False)
    cpdef first_overlap_both(self, const int64_t [:] starts, const int64_t [:] ends, const int64_t [:] indexes):

        cdef int ix = 0
        cdef int length = len(starts)
        cdef int loop_counter = 0
        cdef int nfound = 0

        output_arr = np.zeros(length, dtype=np.int64)
        output_arr_other = np.zeros(length, dtype=np.int64)
        cdef int64_t [::1] output
        cdef int64_t [::1] output_other

        output = output_arr
        output_other = output_arr_other

        cdef cn.IntervalIterator *it
        cdef cn.IntervalIterator *it_alloc

        cdef cn.IntervalMap im_buf[1024]
        if not self.im: # if empty
            return [], []


        for loop_counter in range(length):

            # remember first pointer for dealloc
            ix = cn.find_overlap_start(starts[loop_counter], ends[loop_counter], self.im, self.ntop)

            if ix != -1:
                output[nfound] = indexes[loop_counter]
                output_other[nfound] = self.im[ix].target_id

                nfound += 1

        return output_arr[:nfound], output_arr_other[:nfound]


    @cython.boundscheck(False)
    @cython.wraparound(False)
    @cython.initializedcheck(False)
    cpdef all_containments_both(self, const int64_t [:] starts, const int64_t [:] ends, const int64_t [:] indexes):

        cdef int i
        cdef int nhit = 0
        cdef int length = len(starts)
        cdef int loop_counter = 0
        cdef int nfound = 0
        cdef int64_t start, end
        cdef int spent = 0

        output_arr = np.zeros(length, dtype=np.int64)
        output_arr_other = np.zeros(length, dtype=np.int64)
        cdef int64_t [::1] output
        cdef int64_t [::1] output_other

        output = output_arr
        output_other = output_arr_other

        cdef cn.IntervalIterator *it
        cdef cn.IntervalIterator *it_alloc


        cdef cn.IntervalMap im_buf[1024]
        if not self.im: # if empty
            return [], []


        it_alloc = cn.interval_iterator_alloc()
        it = it_alloc

        for loop_counter in range(length):

            start = starts[loop_counter]
            end = ends[loop_counter]
            spent = 0
            while not spent:
                i = 0
                cn.find_intervals(it, start, end, self.im, self.ntop,
                                self.subheader, self.nlists, im_buf, 1024,
                                &(nhit), &(it)) # GET NEXT BUFFER CHUNK

                while i < nhit:

                    if im_buf[i].start <= start and im_buf[i].end >= end:

                        if nfound >= length:

                            length = nfound * 2
                            output_arr = np.resize(output_arr, length)
                            output_arr_other = np.resize(output_arr_other, length)
                            output = output_arr
                            output_other = output_arr_other

                        output[nfound] = indexes[loop_counter]
                        output_other[nfound] = im_buf[i].target_id

                        nfound += 1
                    i += 1

                if nhit < 1024:
                    spent = 1

            cn.reset_interval_iterator(it_alloc)
            it = it_alloc

        cn.free_interval_iterator(it_alloc)

        return output_arr[:nfound], output_arr_other[:nfound]




    @cython.boundscheck(False)
    @cython.wraparound(False)
    @cython.initializedcheck(False)
    cpdef has_overlaps(self, const int64_t [:] starts, const int64_t [:] ends, const int64_t [:] indexes):

        cdef int i = 0
        cdef int ix = 0
        cdef int length = len(starts)
        cdef int nfound = 0

        if not self.im: # if empty
            return []

        output_arr = np.zeros(length, dtype=np.int64)
        cdef int64_t [::1] output
        output = output_arr

        for i in range(length):

            ix = cn.find_overlap_start(starts[i], ends[i], self.im, self.ntop)

            if ix != -1:
                output[nfound] = indexes[i]
                nfound += 1

            i += 1

        return output_arr[:nfound]



cdef class NCLSIterator:

    cdef cn.IntervalIterator *it
    cdef cn.IntervalIterator *it_alloc
    cdef cn.IntervalMap im_buf[1024]
    cdef int nhit, ihit
    cdef int64_t start, end
    cdef NCLS64 db

    def __cinit__(self, int64_t start, int64_t end, NCLS64 db not None):
        self.it = cn.interval_iterator_alloc()
        self.it_alloc = self.it
        self.start = start
        self.end = end
        self.db = db
        self.nhit = 0
        self.ihit = 0


    def __iter__(self):
        return self


    cdef int cnext(self): # c VERSION OF ITERATOR next METHOD RETURNS INDEX
        cdef int64_t i
        if self.ihit >= self.nhit: # TRY TO GET ONE MORE BUFFER CHUNK OF HITS
            if self.it == NULL: # ITERATOR IS EXHAUSTED
                return -1
            cn.find_intervals(self.it, self.start, self.end, self.db.im, self.db.ntop,
                           self.db.subheader, self.db.nlists, self.im_buf, 1024,
                           &(self.nhit), &(self.it)) # GET NEXT BUFFER CHUNK
            self.ihit = 0 # START ITERATING FROM START OF BUFFER

        if self.ihit < self.nhit: # RETURN NEXT ITEM FROM BUFFER
            i = self.ihit
            self.ihit = self.ihit + 1 # ADVANCE THE BUFFER COUNTER
            return i
        else: # BUFFER WAS EMPTY, NO HITS TO ITERATE OVER...
            return -1


    # PYTHON VERSION OF next RETURNS HIT AS A TUPLE
    def __next__(self): # PYREX USES THIS NON-STANDARD NAME INSTEAD OF next()!!!
        cdef int i
        i = self.cnext()
        if i >= 0:
            return (self.im_buf[i].start, self.im_buf[i].end, self.im_buf[i].target_id)
        else:
            raise StopIteration

    def __dealloc__(self):
        'remember: dealloc cannot call other methods!'
        cn.free_interval_iterator(self.it_alloc)


    def find_overlap(self, int64_t start, int64_t end):
        if not self.im:
            return []

        return NCLSIterator(start, end, self)
