#pykdtree, Fast kd-tree implementation with OpenMP-enabled queries
#
#Copyright (C) 2013 - present  Esben S. Nielsen
#
# This program is free software: you can redistribute it and/or modify it under
# the terms of the GNU Lesser General Public License as published by the Free
# Software Foundation, either version 3 of the License, or
#(at your option) any later version.
#
# This program is distributed in the hope that it will be useful, but WITHOUT
# ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
# FOR A PARTICULAR PURPOSE.  See the GNU Lesser General Public License for more
# details.
#
# You should have received a copy of the GNU Lesser General Public License along
# with this program.  If not, see <http://www.gnu.org/licenses/>.

import numpy as np
cimport numpy as np
from libc.stdint cimport uint64_t, uint32_t, int8_t, uint8_t, UINT32_MAX
cimport cython

np.import_array()

# Number of query points handed to the C search per call
QUERY_BLOCK_SIZE = 8192

# Node structure
cdef struct node_float_int32_t:
    float cut_val
    int8_t cut_dim
    uint32_t start_idx
    uint32_t n
    float cut_bounds_lv
    float cut_bounds_hv
    node_float_int32_t *left_child
    node_float_int32_t *right_child

cdef struct tree_float_int32_t:
    float *bbox
    int8_t no_dims
    uint32_t *pidx
    node_float_int32_t *root

cdef struct node_double_int32_t:
    double cut_val
    int8_t cut_dim
    uint32_t start_idx
    uint32_t n
    double cut_bounds_lv
    double cut_bounds_hv
    node_double_int32_t *left_child
    node_double_int32_t *right_child

cdef struct tree_double_int32_t:
    double *bbox
    int8_t no_dims
    uint32_t *pidx
    node_double_int32_t *root

cdef struct node_float_int64_t:
    float cut_val
    int8_t cut_dim
    uint64_t start_idx
    uint64_t n
    float cut_bounds_lv
    float cut_bounds_hv
    node_float_int64_t *left_child
    node_float_int64_t *right_child

cdef struct tree_float_int64_t:
    float *bbox
    int8_t no_dims
    uint64_t *pidx
    node_float_int64_t *root

cdef struct node_double_int64_t:
    double cut_val
    int8_t cut_dim
    uint64_t start_idx
    uint64_t n
    double cut_bounds_lv
    double cut_bounds_hv
    node_double_int64_t *left_child
    node_double_int64_t *right_child

cdef struct tree_double_int64_t:
    double *bbox
    int8_t no_dims
    uint64_t *pidx
    node_double_int64_t *root

cdef extern tree_float_int32_t* construct_tree_float_int32_t(float *pa, int8_t no_dims, uint32_t n, uint32_t bsp) nogil
cdef extern void search_tree_float_int32_t(tree_float_int32_t *kdtree, float *pa, float *point_coords, uint32_t num_points, uint32_t k, float distance_upper_bound, float eps_fac, uint8_t *mask, uint32_t *closest_idxs, float *closest_dists) nogil
cdef extern void delete_tree_float_int32_t(tree_float_int32_t *kdtree)

cdef extern tree_double_int32_t* construct_tree_double_int32_t(double *pa, int8_t no_dims, uint32_t n, uint32_t bsp) nogil
cdef extern void search_tree_double_int32_t(tree_double_int32_t *kdtree, double *pa, double *point_coords, uint32_t num_points, uint32_t k, double distance_upper_bound, double eps_fac, uint8_t *mask, uint32_t *closest_idxs, double *closest_dists) nogil
cdef extern void delete_tree_double_int32_t(tree_double_int32_t *kdtree)

cdef extern tree_float_int64_t* construct_tree_float_int64_t(float *pa, int8_t no_dims, uint64_t n, uint64_t bsp) nogil
cdef extern void search_tree_float_int64_t(tree_float_int64_t *kdtree, float *pa, float *point_coords, uint64_t num_points, uint64_t k, float distance_upper_bound, float eps_fac, uint8_t *mask, uint64_t *closest_idxs, float *closest_dists) nogil
cdef extern void delete_tree_float_int64_t(tree_float_int64_t *kdtree)

cdef extern tree_double_int64_t* construct_tree_double_int64_t(double *pa, int8_t no_dims, uint64_t n, uint64_t bsp) nogil
cdef extern void search_tree_double_int64_t(tree_double_int64_t *kdtree, double *pa, double *point_coords, uint64_t num_points, uint64_t k, double distance_upper_bound, double eps_fac, uint8_t *mask, uint64_t *closest_idxs, double *closest_dists) nogil
cdef extern void delete_tree_double_int64_t(tree_double_int64_t *kdtree)

cdef class KDTree:
    """kd-tree for fast nearest-neighbour lookup.
    The interface is made to resemble the scipy.spatial kd-tree except
    only Euclidean distance measure is supported.

    :Parameters:
    data_pts : numpy array
        Data points with shape (n , dims)
    leafsize : int, optional
        Maximum number of data points in tree leaf
    """

    cdef tree_float_int32_t *_kdtree_float_int32_t
    cdef tree_double_int32_t *_kdtree_double_int32_t
    cdef tree_float_int64_t *_kdtree_float_int64_t
    cdef tree_double_int64_t *_kdtree_double_int64_t
    cdef readonly bint _use_int32_t
    cdef readonly np.ndarray data_pts
    cdef readonly np.ndarray data
    cdef float *_data_pts_data_float
    cdef double *_data_pts_data_double
    cdef readonly uint64_t n
    cdef readonly int8_t ndim
    cdef readonly uint32_t leafsize

    def __cinit__(KDTree self):
        self._kdtree_float_int32_t = NULL
        self._kdtree_double_int32_t = NULL
        self._kdtree_float_int64_t = NULL
        self._kdtree_double_int64_t = NULL

    def __init__(KDTree self, np.ndarray data_pts not None, int leafsize=16):

        # Check arguments
        if leafsize < 1:
            raise ValueError('leafsize must be greater than zero')
        if data_pts.ndim != 2:
            raise ValueError('data_pts array should have exactly 2 dimensions')
        if data_pts.size == 0:
            raise ValueError('data_pts should be non-empty')

        # Get data content
        cdef np.ndarray[float, ndim=1] data_array_float
        cdef np.ndarray[double, ndim=1] data_array_double

        if data_pts.dtype == np.float32:
            data_array_float = np.ascontiguousarray(data_pts.ravel(), dtype=np.float32)
            self._data_pts_data_float = <float *>data_array_float.data
            self.data_pts = data_array_float
        else:
            data_array_double = np.ascontiguousarray(data_pts.ravel(), dtype=np.float64)
            self._data_pts_data_double = <double *>data_array_double.data
            self.data_pts = data_array_double

        # scipy interface compatibility
        self.data = self.data_pts

        # Get tree info
        self.n = <uint64_t>data_pts.shape[0]
        self._use_int32_t = self.n * data_pts.shape[1] < UINT32_MAX
        self.leafsize = <uint32_t>leafsize
        if data_pts.ndim == 1:
            self.ndim = 1
        elif data_pts.shape[1] > 127:
            raise ValueError('Max 127 dimensions allowed')
        else:
            self.ndim = <int8_t>data_pts.shape[1]

        # Release GIL and construct tree
        if data_pts.dtype == np.float32:
            if self._use_int32_t:
                with nogil:
                    self._kdtree_float_int32_t = construct_tree_float_int32_t(self._data_pts_data_float, self.ndim,
                                                              <uint32_t>self.n, self.leafsize)
            else:
                with nogil:
                    self._kdtree_float_int64_t = construct_tree_float_int64_t(self._data_pts_data_float, self.ndim,
                                                              self.n, self.leafsize)
        else:
            if self._use_int32_t:
                with nogil:
                    self._kdtree_double_int32_t = construct_tree_double_int32_t(self._data_pts_data_double, self.ndim,
                                                                <uint32_t>self.n, self.leafsize)
            else:
                with nogil:
                    self._kdtree_double_int64_t = construct_tree_double_int64_t(self._data_pts_data_double, self.ndim,
                                                                self.n, self.leafsize)


    def query(KDTree self, np.ndarray query_pts not None, k=1, eps=0,
              distance_upper_bound=None, sqr_dists=False, mask=None):
        """Query the kd-tree for nearest neighbors

        :Parameters:
        query_pts : numpy array
            Query points with shape (m, dims)
        k : int
            The number of nearest neighbours to return
        eps : non-negative float
            Return approximate nearest neighbours; the k-th returned value
            is guaranteed to be no further than (1 + eps) times the distance
            to the real k-th nearest neighbour
        distance_upper_bound : non-negative float
            Return only neighbors within this distance.
            This is used to prune tree searches.
        sqr_dists : bool, optional
            Internally pykdtree works with squared distances.
            Determines if the squared or Euclidean distances are returned.
        mask : numpy array, optional
            Array of booleans where neighbors are considered invalid and
            should not be returned. A mask value of True represents an
            invalid pixel. Mask should have shape (n,) to match data points.
            By default all points are considered valid.

        """

        # Check arguments
        if k < 1:
            raise ValueError('Number of neighbours must be greater than zero')
        elif eps < 0:
            raise ValueError('eps must be non-negative')
        elif distance_upper_bound is not None:
            if distance_upper_bound < 0:
                raise ValueError('distance_upper_bound must be non negative')

        # Check dimensions
        if query_pts.ndim == 1:
            q_ndim = 1
        else:
            q_ndim = query_pts.shape[1]

        if self.ndim != q_ndim:
            raise ValueError('Data and query points must have same dimensions')

        # A float32 tree requires float32 query points (any byte order) or
        # integer coordinates, which are converted.  Compare dtype kind and
        # item size instead of the exact dtype object so non-native byte order
        # float32 arrays are accepted.  float64 query points are still rejected
        # for a float32 tree, as before.
        if self.data_pts.dtype == np.float32:
            q_dtype = query_pts.dtype
            if not ((q_dtype.kind == 'f' and q_dtype.itemsize == 4) or
                    q_dtype.kind in ('i', 'u')):
                raise TypeError('Type mismatch. query points must be of type float32 when data points are of type float32')

        if mask is not None and mask.size != self.n:
            raise ValueError('Mask must have the same size as data points')

        # Allocate the result arrays once for the whole query and let the
        # search write each block's results directly into them.  The previous
        # implementation collected block sized result arrays in lists and then
        # concatenated them, which held two full copies of the results in
        # memory at once.
        cdef uint64_t num_qpoints = query_pts.shape[0]
        cdef uint64_t block_size = QUERY_BLOCK_SIZE
        cdef uint64_t num_n = k
        cdef uint64_t result_size = num_qpoints * num_n
        cdef bint use_float32 = (self.data_pts.dtype == np.float32)
        cdef bint use_int32_t = self._use_int32_t

        cdef np.ndarray[float, ndim=1] closest_dists_float
        cdef np.ndarray[double, ndim=1] closest_dists_double
        cdef np.ndarray[uint32_t, ndim=1] closest_idxs_int32_t
        cdef np.ndarray[uint64_t, ndim=1] closest_idxs_int64_t
        cdef float *closest_dists_data_float
        cdef double *closest_dists_data_double
        cdef uint32_t *closest_idxs_data_int32_t
        cdef uint64_t *closest_idxs_data_int64_t
        cdef object closest_dists
        cdef object closest_idxs

        if use_float32:
            closest_dists_float = np.empty(result_size, dtype=np.float32)
            closest_dists = closest_dists_float
            closest_dists_data_float = <float *>closest_dists_float.data
        else:
            closest_dists_double = np.empty(result_size, dtype=np.float64)
            closest_dists = closest_dists_double
            closest_dists_data_double = <double *>closest_dists_double.data

        if use_int32_t:
            closest_idxs_int32_t = np.empty(result_size, dtype=np.uint32)
            closest_idxs = closest_idxs_int32_t
            closest_idxs_data_int32_t = <uint32_t *>closest_idxs_int32_t.data
        else:
            closest_idxs_int64_t = np.empty(result_size, dtype=np.uint64)
            closest_idxs = closest_idxs_int64_t
            closest_idxs_data_int64_t = <uint64_t *>closest_idxs_int64_t.data

        # Convert the mask once instead of once per block.  A contiguous
        # one-byte mask (bool or uint8) can be viewed as uint8 without copying;
        # anything else (strided views, other integer types) is copied once.
        cdef np.ndarray[np.uint8_t, ndim=1] query_mask
        cdef np.uint8_t *query_mask_data
        cdef np.ndarray mask_array
        query_mask_data = NULL
        if mask is not None and num_qpoints != 0:
            mask_array = np.asarray(mask)
            if (mask_array.ndim == 1 and mask_array.flags.c_contiguous and
                    mask_array.dtype.itemsize == 1):
                query_mask = mask_array.view(np.uint8)
            else:
                query_mask = np.ascontiguousarray(mask_array.ravel(), dtype=np.uint8)
            query_mask_data = <uint8_t *>query_mask.data

        # Setup distance_upper_bound
        cdef float dub_float
        cdef double dub_double
        if distance_upper_bound is None:
            dub_float = <float>np.finfo(np.float32).max
            dub_double = <double>np.finfo(np.float64).max
        else:
            dub_float = <float>(distance_upper_bound * distance_upper_bound)
            dub_double = <double>(distance_upper_bound * distance_upper_bound)

        # Set epsilon
        cdef double epsilon_float = <float>eps
        cdef double epsilon_double = <double>eps

        cdef np.ndarray[float, ndim=1] query_array_float
        cdef np.ndarray[double, ndim=1] query_array_double
        cdef float *query_array_data_float
        cdef double *query_array_data_double
        cdef uint64_t start = 0
        cdef uint64_t block_n
        cdef object block_dists
        cdef object block_idxs
        cdef object idx_out

        # Query in blocks of QUERY_BLOCK_SIZE points
        while start < num_qpoints:
            block_n = num_qpoints - start
            if block_n > block_size:
                block_n = block_size

            # Flatten in C order.  The search reads the coordinates of each
            # point interleaved by dimension, so a Fortran ordered query array
            # (e.g. one built by transposing per-coordinate columns, or a
            # transposed slice of a grid) must not be raveled in memory order.
            if use_float32:
                # Query points of a float32 tree are required to be float32.
                query_array_float = np.ascontiguousarray(
                    query_pts[start:start + block_n].ravel(order='C'), dtype=np.float32)
                query_array_data_float = <float *>query_array_float.data
            else:
                query_array_double = np.ascontiguousarray(
                    query_pts[start:start + block_n].ravel(order='C'), dtype=np.float64)
                query_array_data_double = <double *>query_array_double.data

            # Release GIL and query tree
            if use_float32:
                if use_int32_t:
                    with nogil:
                        search_tree_float_int32_t(self._kdtree_float_int32_t, self._data_pts_data_float,
                                          query_array_data_float, <uint32_t>block_n, <uint32_t>num_n, dub_float, epsilon_float,
                                          query_mask_data, closest_idxs_data_int32_t + start * num_n,
                                          closest_dists_data_float + start * num_n)
                else:
                    with nogil:
                        search_tree_float_int64_t(self._kdtree_float_int64_t, self._data_pts_data_float,
                                          query_array_data_float, block_n, num_n, dub_float, epsilon_float,
                                          query_mask_data, closest_idxs_data_int64_t + start * num_n,
                                          closest_dists_data_float + start * num_n)
            else:
                if use_int32_t:
                    with nogil:
                        search_tree_double_int32_t(self._kdtree_double_int32_t, self._data_pts_data_double,
                                          query_array_data_double, <uint32_t>block_n, <uint32_t>num_n, dub_double, epsilon_double,
                                          query_mask_data, closest_idxs_data_int32_t + start * num_n,
                                          closest_dists_data_double + start * num_n)
                else:
                    with nogil:
                        search_tree_double_int64_t(self._kdtree_double_int64_t, self._data_pts_data_double,
                                          query_array_data_double, block_n, num_n, dub_double, epsilon_double,
                                          query_mask_data, closest_idxs_data_int64_t + start * num_n,
                                          closest_dists_data_double + start * num_n)

            # Post-process this block in place.  The temporaries stay block
            # sized, so the full-size result arrays are the only full-size
            # allocations made by the query.
            block_dists = closest_dists[start * num_n:(start + block_n) * num_n]
            block_idxs = closest_idxs[start * num_n:(start + block_n) * num_n]

            if distance_upper_bound is not None: # Mark out of bounds results
                if use_float32:
                    idx_out = (block_dists >= dub_float)
                else:
                    idx_out = (block_dists >= dub_double)

                block_dists[idx_out] = np.inf
                block_idxs[idx_out] = self.n

            if not sqr_dists: # Return actual cartesian distances
                block_dists[:] = np.sqrt(block_dists.astype(np.float64)).astype(self.data_pts.dtype)

            start += block_n

        # Shape result
        if k > 1:
            closest_dists = closest_dists.reshape(num_qpoints, k)
            closest_idxs = closest_idxs.reshape(num_qpoints, k)

        return closest_dists, closest_idxs

    def __dealloc__(KDTree self):
        if self._kdtree_float_int32_t != NULL:
            delete_tree_float_int32_t(self._kdtree_float_int32_t)
        elif self._kdtree_double_int32_t != NULL:
            delete_tree_double_int32_t(self._kdtree_double_int32_t)
        if self._kdtree_float_int64_t != NULL:
            delete_tree_float_int64_t(self._kdtree_float_int64_t)
        elif self._kdtree_double_int64_t != NULL:
            delete_tree_double_int64_t(self._kdtree_double_int64_t)
