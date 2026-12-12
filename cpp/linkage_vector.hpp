/*
  Plain C++ entry point for the "stored data" (vector) linkage routines of
  fastcluster, for programs that do not go through the Python or R bindings.

  This mirrors linkage_vector_wrap() in src/fastcluster_python.cpp for the
  Euclidean metric: same algorithms, same post-processing, same SciPy-style
  output (one row per merge: smaller label, larger label, height, size).
*/
#ifndef FASTCLUSTER_CPP_LINKAGE_VECTOR_HPP
#define FASTCLUSTER_CPP_LINKAGE_VECTOR_HPP

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>
#include <algorithm>

#ifndef fc_isnan
#define fc_isnan(X) ((X)!=(X))
#endif

#include "../src/fastcluster.cpp"
#include "ward_fast.hpp"

namespace fc {

enum vector_method { VM_SINGLE = 0, VM_WARD = 1, VM_CENTROID = 2, VM_MEDIAN = 3 };

inline vector_method parse_method(const std::string & s) {
  if (s == "single") return VM_SINGLE;
  if (s == "ward") return VM_WARD;
  if (s == "centroid") return VM_CENTROID;
  if (s == "median") return VM_MEDIAN;
  throw std::invalid_argument("unknown method: " + s);
}

/*
  Euclidean dissimilarity on a row-major point array. Port of the Euclidean
  part of python_dissimilarity. For Ward/centroid/median the point array is
  modified in place (cluster centroids), so callers hand in a private copy.
*/
class point_dissimilarity {
private:
  t_float * Xa;
  std::ptrdiff_t dim;
  t_index N;
  auto_array_ptr<t_float> Xnew;
  t_index * members;

  point_dissimilarity(point_dissimilarity const &);
  point_dissimilarity & operator=(point_dissimilarity const &);

public:
  point_dissimilarity(t_float * const X, const t_index N_, const std::ptrdiff_t dim_,
                      t_index * const members_, const bool temp_point_array)
    : Xa(X), dim(dim_), N(N_), Xnew(temp_point_array ? (N_-1)*dim_ : 0),
      members(members_) {}

  // Squared Euclidean distance, used by single linkage (square root is
  // taken once on the output, like set_euclidean() in the Python binding).
  inline t_float operator () (const t_index i, const t_index j) const {
    return sqeuclidean<false>(i, j);
  }

  void merge(const t_index i, const t_index j, const t_index newnode) const {
    t_float const * const Pi = i<N ? Xa+i*dim : Xnew+(i-N)*dim;
    t_float const * const Pj = j<N ? Xa+j*dim : Xnew+(j-N)*dim;
    for (t_index k=0; k<dim; ++k) {
      Xnew[(newnode-N)*dim+k] = (Pi[k]*static_cast<t_float>(members[i]) +
                                 Pj[k]*static_cast<t_float>(members[j])) /
        static_cast<t_float>(members[i]+members[j]);
    }
    members[newnode] = members[i]+members[j];
  }

  void merge_weighted(const t_index i, const t_index j, const t_index newnode) const {
    t_float const * const Pi = i<N ? Xa+i*dim : Xnew+(i-N)*dim;
    t_float const * const Pj = j<N ? Xa+j*dim : Xnew+(j-N)*dim;
    for (t_index k=0; k<dim; ++k) {
      Xnew[(newnode-N)*dim+k] = (Pi[k]+Pj[k])*.5;
    }
  }

  void merge_inplace(const t_index i, const t_index j) const {
    t_float const * const Pi = Xa+i*dim;
    t_float * const Pj = Xa+j*dim;
    for (t_index k=0; k<dim; ++k) {
      Pj[k] = (Pi[k]*static_cast<t_float>(members[i]) +
               Pj[k]*static_cast<t_float>(members[j])) /
        static_cast<t_float>(members[i]+members[j]);
    }
    members[j] += members[i];
  }

  void merge_inplace_weighted(const t_index i, const t_index j) const {
    t_float const * const Pi = Xa+i*dim;
    t_float * const Pj = Xa+j*dim;
    for (t_index k=0; k<dim; ++k) {
      Pj[k] = (Pi[k]+Pj[k])*.5;
    }
  }

  inline t_float ward(const t_index i, const t_index j) const {
    t_float mi = static_cast<t_float>(members[i]);
    t_float mj = static_cast<t_float>(members[j]);
    return sqeuclidean<true>(i,j)*mi*mj/(mi+mj);
  }

  inline t_float ward_initial(const t_index i, const t_index j) const {
    // alias for sqeuclidean
    // Factor 2!!!
    return sqeuclidean<true>(i,j);
  }

  inline static t_float ward_initial_conversion(const t_float min) {
    return min*.5;
  }

  inline t_float ward_extended(const t_index i, const t_index j) const {
    t_float mi = static_cast<t_float>(members[i]);
    t_float mj = static_cast<t_float>(members[j]);
    return sqeuclidean_extended(i,j)*mi*mj/(mi+mj);
  }

  template <const bool check_NaN>
  t_float sqeuclidean(const t_index i, const t_index j) const {
    t_float sum = 0;
    t_float const * Pi = Xa+i*dim;
    t_float const * Pj = Xa+j*dim;
    for (t_index k=0; k<dim; ++k) {
      t_float diff = Pi[k] - Pj[k];
      sum += diff*diff;
    }
    if (check_NaN) {
      if (fc_isnan(sum))
        throw(nan_error());
    }
    return sum;
  }

  t_float sqeuclidean_extended(const t_index i, const t_index j) const {
    t_float sum = 0;
    t_float const * Pi = i<N ? Xa+i*dim : Xnew+(i-N)*dim;
    t_float const * Pj = j<N ? Xa+j*dim : Xnew+(j-N)*dim;
    for (t_index k=0; k<dim; ++k) {
      t_float diff = Pi[k] - Pj[k];
      sum += diff*diff;
    }
    if (fc_isnan(sum))
      throw(nan_error());
    return sum;
  }
};

/*
  SciPy-format dendrogram from the merge list. Same as
  generate_SciPy_dendrogram() in src/fastcluster_python.cpp.
*/
template <const bool sorted>
static void scipy_dendrogram(t_float * const Z, cluster_result & Z2, const t_index N) {
  union_find nodes(sorted ? 0 : N);
  if (!sorted) {
    std::stable_sort(Z2[0], Z2[N-1]);
  }
  t_float * out = Z;
  t_index node1, node2;
  for (node const * NN=Z2[0]; NN!=Z2[N-1]; ++NN) {
    if (sorted) {
      node1 = NN->node1;
      node2 = NN->node2;
    }
    else {
      node1 = nodes.Find(NN->node1);
      node2 = nodes.Find(NN->node2);
      nodes.Union(node1, node2);
    }
    t_float s1 = node1<N ? 1 : Z[(node1-N)*4+3];
    t_float s2 = node2<N ? 1 : Z[(node2-N)*4+3];
    if (node1<node2) {
      *(out++) = static_cast<t_float>(node1);
      *(out++) = static_cast<t_float>(node2);
    }
    else {
      *(out++) = static_cast<t_float>(node2);
      *(out++) = static_cast<t_float>(node1);
    }
    *(out++) = NN->dist;
    *(out++) = s1 + s2;
  }
}

/*
  Cluster N points of dimension dim (row-major, X is not modified).
  Z receives (N-1)*4 values. Throws nan_error on NaN input.
*/
inline void linkage_vector(const t_float * X, const t_index N, const std::ptrdiff_t dim,
                           const vector_method method, t_float * const Z) {
  if (N < 2) return;
  if (N > MAX_INDEX/4 || dim < 1)
    throw std::invalid_argument("data set too big or empty");

  if (method==VM_WARD && ward_fast(X, N, dim, Z))
    return;

  cluster_result Z2(N-1);
  auto_array_ptr<t_index> members;
  if (method==VM_WARD || method==VM_CENTROID) {
    members.init(2*N-1, 1);
  }
  std::vector<t_float> work(X, X + static_cast<std::size_t>(N)*static_cast<std::size_t>(dim));
  const bool temp_point_array = (method==VM_CENTROID || method==VM_MEDIAN);
  point_dissimilarity dist(work.data(), N, dim, members, temp_point_array);

  switch (method) {
  case VM_SINGLE:
    MST_linkage_core_vector(N, dist, Z2);
    break;
  case VM_WARD:
    generic_linkage_vector<METHOD_VECTOR_WARD>(N, dist, Z2);
    break;
  case VM_CENTROID:
    generic_linkage_vector_alternative<METHOD_VECTOR_CENTROID>(N, dist, Z2);
    break;
  default:
    generic_linkage_vector_alternative<METHOD_VECTOR_MEDIAN>(N, dist, Z2);
  }

  if (method==VM_WARD)
    Z2.sqrtdouble(0);
  else
    Z2.sqrt();

  if (method!=VM_SINGLE) {
    scipy_dendrogram<true>(Z, Z2, N);
  }
  else {
    scipy_dendrogram<false>(Z, Z2, N);
  }
}

} // namespace fc

#endif
