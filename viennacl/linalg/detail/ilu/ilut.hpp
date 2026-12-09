#ifndef VIENNACL_LINALG_DETAIL_ILUT_HPP_
#define VIENNACL_LINALG_DETAIL_ILUT_HPP_

/* =========================================================================
   Copyright (c) 2010-2016, Institute for Microelectronics,
                            Institute for Analysis and Scientific Computing,
                            TU Wien.
   Portions of this software are copyright by UChicago Argonne, LLC.

                            -----------------
                  ViennaCL - The Vienna Computing Library
                            -----------------

   Project Head:    Karl Rupp                   rupp@iue.tuwien.ac.at

   (A list of authors and contributors can be found in the manual)

   License:         MIT (X11), see file LICENSE in the base directory
============================================================================= */

/** @file viennacl/linalg/detail/ilu/ilut.hpp
    @brief Implementations of an incomplete factorization preconditioner with threshold (ILUT)
*/

#include <vector>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include "viennacl/forwards.h"
#include "viennacl/tools/tools.hpp"

#include "viennacl/linalg/detail/ilu/common.hpp"
#include "viennacl/compressed_matrix.hpp"

#include "viennacl/linalg/host_based/common.hpp"

#include <map>

namespace viennacl
{
namespace linalg
{

/** @brief A tag for incomplete LU factorization with threshold (ILUT)
*/
class ilut_tag
{
  public:
    /** @brief The constructor.
    *
    * @param entries_per_row        Number of nonzero entries per row in L and U. Note that L and U are stored in a single matrix, thus there are 2*entries_per_row in total.
    * @param drop_tolerance         The drop tolerance for ILUT
    * @param with_level_scheduling  Flag for enabling level scheduling on GPUs.
    */
    ilut_tag(unsigned int entries_per_row = 20,
             double       drop_tolerance = 1e-4,
             bool         with_level_scheduling = false)
      : entries_per_row_(entries_per_row),
        drop_tolerance_(drop_tolerance),
        use_level_scheduling_(with_level_scheduling),
        solve_iters_(0) {}

    void set_drop_tolerance(double tol)
    {
      if (tol > 0)
        drop_tolerance_ = tol;
    }
    double get_drop_tolerance() const { return drop_tolerance_; }

    void set_entries_per_row(unsigned int e)
    {
      if (e > 0)
        entries_per_row_ = e;
    }

    unsigned int get_entries_per_row() const { return entries_per_row_; }

    bool use_level_scheduling() const { return use_level_scheduling_; }
    void use_level_scheduling(bool b) { use_level_scheduling_ = b; }

    /** @brief Specifies whether approximate solves (via truncated Neumann series) should be used instead of triangular solvers.
      *
      * @param iters    Number of relaxations of the form y = (I - DW)x + Db, where D is the inverse of the diagonal entries of the (upper or lower triangular) matrix W.
      */
    void approximate_solves(unsigned int iters) { solve_iters_ = iters; }
    /** @brief Returns the number of iterations for approximate solves. Returns 0 if no approximate solvers are used. */
    unsigned int approximate_solves() const { return solve_iters_; }

  private:
    unsigned int entries_per_row_;
    double       drop_tolerance_;
    bool         use_level_scheduling_;
    unsigned int solve_iters_;
};


namespace detail
{
  /** @brief Helper struct for holding a sparse vector in linear memory. For internal use only.
    *
    * Unfortunately, the 'naive' implementation using a std::map<> is almost always too slow.
    *
    */
  template<typename NumericT>
  struct ilut_sparse_vector
  {
    ilut_sparse_vector(vcl_size_t alloc_size = 0) : size_(0), col_indices_(alloc_size), elements_(alloc_size) {}

    void resize_if_bigger(vcl_size_t s)
    {
      if (s > elements_.size())
      {
        col_indices_.resize(s);
        elements_.resize(s);
      }
      size_ = s;
    }

    vcl_size_t size_;
    std::vector<unsigned int> col_indices_;
    std::vector<NumericT>     elements_;
  };

  /** @brief Growable contiguous array whose backing buffer can be released (ownership transferred) without copying. For internal use only.
    *
    * Backed by malloc/realloc/free (not new[]) so that the storage can be shrunk
    * in place after the sizing pass. A shrinking realloc never raises the RSS
    * high-water mark (it either truncates the existing mapping or allocates a
    * strictly smaller block), which lets pass 2 run against exact-fit buffers
    * instead of carrying geometric growth slack. Geometric growth keeps the
    * number of reallocations logarithmic. Only trivially copyable numeric scalar
    * types are stored, so realloc is valid.
    */
  template<typename T>
  class ilut_growing_array
  {
  public:
    explicit ilut_growing_array(vcl_size_t initial_capacity = 0) : data_(NULL), size_(0), capacity_(0)
    {
      if (initial_capacity > 0)
      {
        data_ = static_cast<T*>(std::malloc(sizeof(T) * initial_capacity));
        capacity_ = initial_capacity;
      }
    }
    ~ilut_growing_array() { std::free(data_); }

    void reserve(vcl_size_t new_capacity)
    {
      if (new_capacity <= capacity_)
        return;
      // Doubling keeps the number of reallocations logarithmic; fewer, larger
      // reallocations give a lower RSS high-water mark than many small ones,
      // because freed large blocks remain resident in the OS peak accounting.
      vcl_size_t grown = capacity_ ? capacity_ : 1;
      while (grown < new_capacity)
        grown *= 2;
      data_ = static_cast<T*>(std::realloc(data_, sizeof(T) * grown));
      capacity_ = grown;
    }

    void push_back(T const & value)
    {
      if (size_ == capacity_)
        reserve(size_ + 1);
      data_[size_++] = value;
    }

    /** @brief Resets the logical size to zero without releasing the backing storage, so a second sweep can reuse it. */
    void clear() { size_ = 0; }

    /** @brief Reallocates to an exact-fit, never-larger buffer. Cannot raise the RSS high-water mark. */
    void shrink_to_fit()
    {
      if (capacity_ == size_)
        return;
      if (size_ == 0)
      {
        std::free(data_);
        data_ = NULL;
        capacity_ = 0;
        return;
      }
      T * shrunk = static_cast<T*>(std::realloc(data_, sizeof(T) * size_));
      if (shrunk != NULL)   // a shrinking realloc only fails in pathological cases; then keep the old buffer
      {
        data_ = shrunk;
        capacity_ = size_;
      }
    }

    /** @brief Relinquishes ownership of the buffer; the caller becomes responsible for free()-ing it. */
    T * release()
    {
      T * released = data_;
      data_ = NULL;
      size_ = 0;
      capacity_ = 0;
      return released;
    }

    vcl_size_t size() const { return size_; }
    T       * data()       { return data_; }
    T const * data() const { return data_; }
    T       * ptr(vcl_size_t j)       { return data_ + j; }
    T const * ptr(vcl_size_t j) const { return data_ + j; }
    void begin_row(vcl_size_t) {}   // contiguous storage: rows never straddle
    T       & operator[](vcl_size_t j)       { return data_[j]; }
    T const & operator[](vcl_size_t j) const { return data_[j]; }

  private:
    ilut_growing_array(ilut_growing_array const &);
    ilut_growing_array & operator=(ilut_growing_array const &);

    T * data_;
    vcl_size_t size_;
    vcl_size_t capacity_;
  };

  /** @brief Deleter that frees a malloc-backed typed array held through a char* memory handle. */
  template<typename T>
  struct ilut_typed_array_deleter
  {
    void operator()(char * p) const { std::free(reinterpret_cast<void*>(p)); }
  };

  /** @brief Write-only sink that only counts appended entries, allocating no storage. For internal use only.
    *
    * Used in the sizing pass for the L factor: lower-triangular entries are
    * never read back during the factorization (only previously computed U rows
    * are), so the first pass merely needs their per-row counts.
    */
  template<typename T>
  class ilut_counting_array
  {
  public:
    explicit ilut_counting_array(vcl_size_t = 0) : size_(0) {}
    void push_back(T const &) { ++size_; }
    void begin_row(vcl_size_t) {}
    vcl_size_t size() const  { return size_; }
    // Never dereferenced: counting sinks are only used for write-only factors.
    T       * data()        { return NULL; }
    T const * data() const  { return NULL; }
    T       * ptr(vcl_size_t)       { return NULL; }
    T const * ptr(vcl_size_t) const { return NULL; }
  private:
    vcl_size_t size_;
  };

  /** @brief Exact-fit, non-growing buffer populated in the second factorization pass. For internal use only.
    *
    * Its capacity is the exact number of entries determined by the first pass,
    * so there is neither geometric slack nor any reallocation transient.
    */
  template<typename T>
  class ilut_fixed_array
  {
  public:
    explicit ilut_fixed_array(vcl_size_t capacity)
      : data_(capacity ? static_cast<T*>(std::malloc(sizeof(T) * capacity)) : NULL), size_(0), capacity_(capacity) {}
    ~ilut_fixed_array() { std::free(data_); }

    void push_back(T const & value) { data_[size_++] = value; }
    void begin_row(vcl_size_t) {}   // contiguous exact-fit storage

    /** @brief Relinquishes ownership of the exact-fit buffer. */
    T * release()
    {
      T * released = data_;
      data_ = NULL;
      size_ = 0;
      capacity_ = 0;
      return released;
    }

    vcl_size_t size() const { return size_; }
    T       * data()       { return data_; }
    T const * data() const { return data_; }
    T       * ptr(vcl_size_t j)       { return data_ + j; }
    T const * ptr(vcl_size_t j) const { return data_ + j; }

  private:
    ilut_fixed_array(ilut_fixed_array const &);
    ilut_fixed_array & operator=(ilut_fixed_array const &);

    T * data_;
    vcl_size_t size_;
    vcl_size_t capacity_;
  };

  /** @brief Wraps an owned raw array in a ViennaCL host memory handle without copying. */
  template<typename T>
  viennacl::backend::mem_handle adopt_as_mem_handle(T * data, vcl_size_t count)
  {
    viennacl::backend::mem_handle handle;
    handle.switch_active_handle_id(viennacl::MAIN_MEMORY);
    handle.ram_handle() = viennacl::tools::shared_ptr<char>(reinterpret_cast<char*>(data), detail::ilut_typed_array_deleter<T>());
    handle.raw_size(sizeof(T) * count);
    return handle;
  }

  /** @brief Subtracts a scaled sparse vector u from a sparse vector w and writes the output to z: z = w - alpha * u
    *
    * Sparsity pattern of u and w are usually different.
    *
    * @return Length of new vector
    */
  template<typename IndexT, typename NumericT>
  IndexT merge_subtract_sparse_rows(IndexT const * w_coords, NumericT const * w_elements, IndexT w_size,
                                    IndexT const * u_coords, NumericT const * u_elements, IndexT u_size, NumericT alpha,
                                    IndexT       * z_coords, NumericT       * z_elements)
  {
    IndexT index_w = 0;
    IndexT index_u = 0;
    IndexT index_z = 0;

    while (1)
    {
      if (index_w < w_size && index_u < u_size)
      {
        if (w_coords[index_w] < u_coords[index_u])
        {
          z_coords[index_z]     = w_coords[index_w];
          z_elements[index_z++] = w_elements[index_w++];
        }
        else if (w_coords[index_w] == u_coords[index_u])
        {
          z_coords[index_z]     = w_coords[index_w];
          z_elements[index_z++] = w_elements[index_w++] - alpha * u_elements[index_u++];
        }
        else
        {
          z_coords[index_z]     = u_coords[index_u];
          z_elements[index_z++] = - alpha * u_elements[index_u++];
        }
      }
      else if (index_w == w_size && index_u < u_size)
      {
        z_coords[index_z]     = u_coords[index_u];
        z_elements[index_z++] = - alpha * u_elements[index_u++];
      }
      else if (index_w < w_size && index_u == u_size)
      {
        z_coords[index_z]     = w_coords[index_w];
        z_elements[index_z++] = w_elements[index_w++];
      }
      else
        return index_z;
    }
  }

  template<typename SizeT, typename NumericT>
  void insert_with_value_sort(std::vector<std::pair<SizeT, NumericT> > & map,
                              SizeT index, NumericT value)
  {
    NumericT abs_value = std::fabs(value);
    if (abs_value > 0)
    {
      // find first element with smaller absolute value:
      std::size_t first_smaller_index = 0;
      while (first_smaller_index < map.size() && std::fabs(map[first_smaller_index].second) > abs_value)
        ++first_smaller_index;

      std::pair<SizeT, NumericT> tmp(index, value);
      for (std::size_t j=first_smaller_index; j<map.size(); ++j)
        std::swap(map[j], tmp);
    }
  }

}

/** @brief Single ILUT factorization sweep writing into the supplied factor sinks.
    *
    * Templated on the storage behind the L and U factors so it can run once with
    * counting/growing sinks (sizing pass) and once with exact-fit fixed sinks
    * (assembly pass). The L sinks are write-only (lower rows are never read
    * back), whereas the U sinks must support data() because previously computed
    * U rows enter the elimination.
    */
template<typename NumericT, typename LColArrayT, typename LValArrayT, typename UColArrayT, typename UValArrayT>
void ilut_factorize_impl(viennacl::compressed_matrix<NumericT> const & A,
                         ilut_tag const & tag,
                         std::vector<unsigned int> & row_buffer_L,
                         std::vector<unsigned int> & row_buffer_U,
                         LColArrayT & col_buffer_L,
                         LValArrayT & elements_L,
                         UColArrayT & col_buffer_U,
                         UValArrayT & elements_U)
{
  vcl_size_t const N = A.size1();
  vcl_size_t avg_nnz_per_row = static_cast<vcl_size_t>(A.nnz() / A.size1());

  // Ping-pong work vectors for the row currently being eliminated. They grow on
  // demand to the largest row working set, so no fixed upper bound on fill-in
  // (and hence no fixed-size buffer) is assumed.
  detail::ilut_sparse_vector<NumericT> w1(tag.get_entries_per_row() * (avg_nnz_per_row + 10));
  detail::ilut_sparse_vector<NumericT> w2(tag.get_entries_per_row() * (avg_nnz_per_row + 10));
  detail::ilut_sparse_vector<NumericT> * w_in  = &w1;
  detail::ilut_sparse_vector<NumericT> * w_out = &w2;

  NumericT     const * elements_A   = viennacl::linalg::host_based::detail::extract_raw_pointer<NumericT>(A.handle());
  unsigned int const * row_buffer_A = viennacl::linalg::host_based::detail::extract_raw_pointer<unsigned int>(A.handle1());
  unsigned int const * col_buffer_A = viennacl::linalg::host_based::detail::extract_raw_pointer<unsigned int>(A.handle2());

  std::vector<std::pair<unsigned int, NumericT> > sorted_entries_L(tag.get_entries_per_row());
  std::vector<std::pair<unsigned int, NumericT> > sorted_entries_U(tag.get_entries_per_row());

  for (vcl_size_t i=0; i<N; ++i)  // Line 1
  {
    std::fill(sorted_entries_L.begin(), sorted_entries_L.end(), std::pair<unsigned int, NumericT>(0, NumericT(0)));
    std::fill(sorted_entries_U.begin(), sorted_entries_U.end(), std::pair<unsigned int, NumericT>(0, NumericT(0)));

    // begin_row() is a no-op for contiguous sinks; it is retained only to share
    // this routine with non-contiguous sink implementations. A factor row holds
    // at most entries_per_row entries plus the U diagonal.
    vcl_size_t max_row_size = static_cast<vcl_size_t>(tag.get_entries_per_row()) + 1;
    col_buffer_L.begin_row(max_row_size);
    elements_L.begin_row(max_row_size);
    col_buffer_U.begin_row(max_row_size);
    elements_U.begin_row(max_row_size);

    //line 2: set up w
    w_in->resize_if_bigger(row_buffer_A[i+1] - row_buffer_A[i]);
    NumericT row_norm = 0;
    NumericT diag_ref = 0;   // original diagonal entry A[i][i], captured while filling the row
    unsigned int k = 0;
    for (unsigned int j = row_buffer_A[i]; j < row_buffer_A[i+1]; ++j, ++k)
    {
      unsigned int col = col_buffer_A[j];
      NumericT entry = elements_A[j];
      w_in->col_indices_[k] = col;
      w_in->elements_[k] = entry;
      row_norm += entry * entry;
      if (col == static_cast<unsigned int>(i))
        diag_ref = entry;
    }
    row_norm = std::sqrt(row_norm);
    diag_ref = std::fabs(diag_ref);
    // The quantities tested against this threshold below are the elimination
    // multipliers w_k/a_kk, which are dimensionless. Comparing them with an
    // absolute row norm makes the dropping depend on the physical scaling of
    // the matrix: for an SI-assembled matrix the row norm carries the factor
    // k/h^2 (up to ~1e8 here), so every O(1) multiplier was silently dropped
    // and the preconditioner degenerated. Normalising the row norm by the
    // row's own (same-scale) diagonal entry yields a scale-invariant threshold
    // and reproduces the dimensionless-assembly behaviour for any units.
    NumericT relative_row_norm = (diag_ref > NumericT(0)) ? (row_norm / diag_ref) : row_norm;
    NumericT tau_i = static_cast<NumericT>(tag.get_drop_tolerance()) * relative_row_norm;

    //line 3: Iterate over lower diagonal parts of A:
    k = 0;
    unsigned int current_col = (row_buffer_A[i+1] > row_buffer_A[i]) ? w_in->col_indices_[k] : static_cast<unsigned int>(i); // mind empty rows here!
    while (current_col < i)
    {
      //line 4: pivot U[k][k], stored as the first entry of the finalized U row k
      NumericT a_kk = elements_U.ptr(row_buffer_U[current_col])[0];

      NumericT w_k_entry = w_in->elements_[k] / a_kk;
      w_in->elements_[k] = w_k_entry;

      //lines 5,6: (dropping rule to w_k)
      if ( std::fabs(w_k_entry) > tau_i)
      {
        //line 7:
        unsigned int row_U_begin = row_buffer_U[current_col];
        unsigned int row_U_end   = row_buffer_U[current_col + 1];

        if (row_U_end > row_U_begin)
        {
          w_out->resize_if_bigger(w_in->size_ + (row_U_end - row_U_begin) - 1);
          w_out->size_ = detail::merge_subtract_sparse_rows(&(w_in->col_indices_[0]), &(w_in->elements_[0]), static_cast<unsigned int>(w_in->size_),
                                                            col_buffer_U.ptr(row_U_begin + 1), elements_U.ptr(row_U_begin + 1), (row_U_end - row_U_begin) - 1, w_k_entry,
                                                            &(w_out->col_indices_[0]), &(w_out->elements_[0])
                                                           );
          ++k;
        }
      }
      else // drop element
      {
        w_out->resize_if_bigger(w_in->size_ - 1);
        for (unsigned int r = 0; r < k; ++r)
        {
          w_out->col_indices_[r] = w_in->col_indices_[r];
          w_out->elements_[r]    = w_in->elements_[r];
        }
        for (unsigned int r = k+1; r < w_in->size_; ++r)
        {
          w_out->col_indices_[r-1] = w_in->col_indices_[r];
          w_out->elements_[r-1]    = w_in->elements_[r];
        }

        // Note: No increment to k here, element was dropped!
      }

      // swap pointers to w1 and w2
      std::swap(w_in, w_out);

      // process next entry:
      current_col = (k < w_in->size_) ? w_in->col_indices_[k] : static_cast<unsigned int>(i);
    } // while()

    // Line 10: Apply a dropping rule to w
    // To do so, we write values to a temporary array
    NumericT diag_value = 0;   // U[i][i] for this row, stored as the first U entry below
    for (unsigned int r = 0; r < w_in->size_; ++r)
    {
      unsigned int col   = w_in->col_indices_[r];
      NumericT     value = w_in->elements_[r];

      if (col < i) // entry for L:
        detail::insert_with_value_sort(sorted_entries_L, col, value);
      else if (col == i) // do not drop diagonal element
      {
        diag_value = value;
        if (value <= 0 && value >= 0)
        {
          std::cerr << "ViennaCL: FATAL ERROR in ILUT(): Diagonal entry computed to zero (" << value << ") in row " << i << "!" << std::endl;
          throw zero_on_diagonal_exception("ILUT zero diagonal!");
        }
      }
      else // entry for U:
        detail::insert_with_value_sort(sorted_entries_U, col, value);
    }

    // Lines 10-12: Apply the dropping rule to w, then retain the largest p
    // surviving values for L and U. The threshold drop (Saad Alg. 10.6 drops
    // every entry below the row's relative threshold before keeping the p
    // largest) is applied here as well; without it the upper factor retained
    // up to p entries per row regardless of the user-supplied drop tolerance,
    // inflating the factors far beyond their useful size.
    std::sort(sorted_entries_L.begin(), sorted_entries_L.end());
    for (unsigned int j=0; j<tag.get_entries_per_row(); ++j)
      if (std::fabs(sorted_entries_L[j].second) > tau_i)
      {
        col_buffer_L.push_back(sorted_entries_L[j].first);
        elements_L.push_back(sorted_entries_L[j].second);
      }
    row_buffer_L[i+1] = static_cast<unsigned int>(elements_L.size());

    col_buffer_U.push_back(static_cast<unsigned int>(i));
    elements_U.push_back(diag_value);
    std::sort(sorted_entries_U.begin(), sorted_entries_U.end());
    for (unsigned int j=0; j<tag.get_entries_per_row(); ++j)
      if (std::fabs(sorted_entries_U[j].second) > tau_i)
      {
        col_buffer_U.push_back(sorted_entries_U[j].first);
        elements_U.push_back(sorted_entries_U[j].second);
      }
    row_buffer_U[i+1] = static_cast<unsigned int>(elements_U.size());
  } //for i
}

/** @brief Implementation of a ILU-preconditioner with threshold. Optimized implementation for compressed_matrix.
*
* refer to Algorithm 10.6 by Saad's book (1996 edition)
*
* Two host passes are run. The sizing pass stores U (which the elimination must
* read back) in growable buffers and only counts L, yielding the exact retained
* factor sizes. The assembly pass then reruns the identical factorization into
* exact-fit, non-growing buffers for L and reuses the (already large enough) U
* buffers, so no second full-size U allocation is made and the high-water mark
* stays close to the live factor size.
*
*  @param A       The input matrix. Either a compressed_matrix or of type std::vector< std::map<T, U> >
*  @param L       The output matrix for L.
*  @param U       The output matrix for U.
*  @param tag     An ilut_tag in order to dispatch among several other preconditioners.
*/
template<typename NumericT>
void precondition(viennacl::compressed_matrix<NumericT> const & A,
                  viennacl::compressed_matrix<NumericT>       & L,
                  viennacl::compressed_matrix<NumericT>       & U,
                  ilut_tag const & tag)
{
  assert(A.size1() == L.size1() && bool("Output matrix size mismatch") );
  assert(A.size1() == U.size1() && bool("Output matrix size mismatch") );

  vcl_size_t const N = A.size1();
  vcl_size_t nnz_L = 0, nnz_U = 0;

  // ---- Pass 1: determine the exact retained factor sizes. L is only counted;
  // U is stored because subsequent rows read it during elimination. The U
  // buffers are retained and reused by pass 2 (their capacity covers nnz_U).
  std::vector<unsigned int> row_buffer_L(N + 1, 0);
  std::vector<unsigned int> row_buffer_U(N + 1, 0);
  detail::ilut_growing_array<unsigned int>  col_buffer_U(A.nnz() + A.size1());
  detail::ilut_growing_array<NumericT>      elements_U(A.nnz() + A.size1());
  {
    detail::ilut_counting_array<unsigned int>  col_buffer_L;
    detail::ilut_counting_array<NumericT>      elements_L;

    ilut_factorize_impl<NumericT>(A, tag, row_buffer_L, row_buffer_U,
                                  col_buffer_L, elements_L, col_buffer_U, elements_U);
    nnz_L = col_buffer_L.size();
    nnz_U = col_buffer_U.size();
  }

  // Trim the geometric growth slack from the reused U buffers. This is a
  // shrinking reallocation: it can never increase the RSS high-water mark (it
  // truncates in place or returns a strictly smaller block), so pass 2 runs
  // against exact-fit U storage without introducing a new large allocation.
  col_buffer_U.shrink_to_fit();
  elements_U.shrink_to_fit();

  // ---- Pass 2: assemble L into exact-fit buffers (no reallocation) and refill
  // the reused U buffers in place. The row offset arrays are reused.
  std::fill(row_buffer_L.begin(), row_buffer_L.end(), 0);
  std::fill(row_buffer_U.begin(), row_buffer_U.end(), 0);
  detail::ilut_fixed_array<unsigned int> col_buffer_L(nnz_L);
  detail::ilut_fixed_array<NumericT>     elements_L(nnz_L);
  col_buffer_U.clear();
  elements_U.clear();

  ilut_factorize_impl<NumericT>(A, tag, row_buffer_L, row_buffer_U,
                                col_buffer_L, elements_L, col_buffer_U, elements_U);

  // Transfer ownership of the factor buffers to the output matrices (no copy);
  // only the small row-start arrays are copied.
  viennacl::backend::mem_handle row_handle_L, col_handle_L, elem_handle_L;
  viennacl::backend::mem_handle row_handle_U, col_handle_U, elem_handle_U;
  viennacl::context host_ctx(viennacl::MAIN_MEMORY);
  viennacl::backend::memory_create(row_handle_L, sizeof(unsigned int) * (N + 1), host_ctx, &(row_buffer_L[0]));
  col_handle_L  = detail::adopt_as_mem_handle(col_buffer_L.release(), nnz_L);
  elem_handle_L = detail::adopt_as_mem_handle(elements_L.release(), nnz_L);
  viennacl::backend::memory_create(row_handle_U, sizeof(unsigned int) * (N + 1), host_ctx, &(row_buffer_U[0]));
  col_handle_U  = detail::adopt_as_mem_handle(col_buffer_U.release(), nnz_U);
  elem_handle_U = detail::adopt_as_mem_handle(elements_U.release(), nnz_U);

  L.adopt_host_csr(row_handle_L, col_handle_L, elem_handle_L, N, N, nnz_L);
  U.adopt_host_csr(row_handle_U, col_handle_U, elem_handle_U, N, N, nnz_U);
}


/** @brief ILUT preconditioner class, can be supplied to solve()-routines
*/
template<typename MatrixT>
class ilut_precond
{
  typedef typename MatrixT::value_type      NumericType;

public:
  ilut_precond(MatrixT const & mat, ilut_tag const & tag) : tag_(tag), L_(mat.size1(), mat.size2()), U_(mat.size1(), mat.size2())
  {
    //initialize preconditioner:
    //std::cout << "Start CPU precond" << std::endl;
    init(mat);
    //std::cout << "End CPU precond" << std::endl;
  }

  template<typename VectorT>
  void apply(VectorT & vec) const
  {
    //Note: Since vec can be a rather arbitrary vector type, we call the more generic version in the backend manually:
    {
      unsigned int const * row_buffer = viennacl::linalg::host_based::detail::extract_raw_pointer<unsigned int>(L_.handle1());
      unsigned int const * col_buffer = viennacl::linalg::host_based::detail::extract_raw_pointer<unsigned int>(L_.handle2());
      NumericType  const * elements   = viennacl::linalg::host_based::detail::extract_raw_pointer<NumericType>(L_.handle());

      viennacl::linalg::host_based::detail::csr_inplace_solve<NumericType>(row_buffer, col_buffer, elements, vec, L_.size2(), unit_lower_tag());
    }
    {
      unsigned int const * row_buffer = viennacl::linalg::host_based::detail::extract_raw_pointer<unsigned int>(U_.handle1());
      unsigned int const * col_buffer = viennacl::linalg::host_based::detail::extract_raw_pointer<unsigned int>(U_.handle2());
      NumericType  const * elements   = viennacl::linalg::host_based::detail::extract_raw_pointer<NumericType>(U_.handle());

      viennacl::linalg::host_based::detail::csr_inplace_solve<NumericType>(row_buffer, col_buffer, elements, vec, U_.size2(), upper_tag());
    }
  }

private:
  void init(MatrixT const & mat)
  {
    viennacl::context host_context(viennacl::MAIN_MEMORY);
    viennacl::compressed_matrix<NumericType> temp;
    viennacl::switch_memory_context(temp, host_context);
    viennacl::switch_memory_context(L_, host_context);
    viennacl::switch_memory_context(U_, host_context);

    viennacl::copy(mat, temp);

    viennacl::linalg::precondition(temp, L_, U_, tag_);
  }

  ilut_tag tag_;
  viennacl::compressed_matrix<NumericType> L_;
  viennacl::compressed_matrix<NumericType> U_;
};


/** @brief ILUT preconditioner class, can be supplied to solve()-routines.
*
*  Specialization for compressed_matrix
*/
template<typename NumericT, unsigned int AlignmentV>
class ilut_precond< viennacl::compressed_matrix<NumericT, AlignmentV> >
{
typedef viennacl::compressed_matrix<NumericT, AlignmentV>   MatrixType;

public:
  ilut_precond(MatrixType const & mat, ilut_tag const & tag)
    : tag_(tag),
      L_(mat.size1(), mat.size2(), viennacl::traits::context(mat)),
      U_(mat.size1(), mat.size2(), viennacl::traits::context(mat)),
      x_k_(mat.size1(), viennacl::traits::context(mat)),
      b_(mat.size1(), viennacl::traits::context(mat))
  {
    //initialize preconditioner:
    //std::cout << "Start GPU precond" << std::endl;
    init(mat);
    //std::cout << "End GPU precond" << std::endl;
  }

  void apply(viennacl::vector<NumericT> & vec) const
  {
    if (vec.handle().get_active_handle_id() != viennacl::MAIN_MEMORY)
    {
      if (tag_.use_level_scheduling())
      {
        //std::cout << "Using multifrontal on GPU..." << std::endl;
        detail::level_scheduling_substitute(vec,
                                            multifrontal_L_row_index_arrays_,
                                            multifrontal_L_row_buffers_,
                                            multifrontal_L_col_buffers_,
                                            multifrontal_L_element_buffers_,
                                            multifrontal_L_row_elimination_num_list_);

        vec = viennacl::linalg::element_div(vec, multifrontal_U_diagonal_);

        detail::level_scheduling_substitute(vec,
                                            multifrontal_U_row_index_arrays_,
                                            multifrontal_U_row_buffers_,
                                            multifrontal_U_col_buffers_,
                                            multifrontal_U_element_buffers_,
                                            multifrontal_U_row_elimination_num_list_);

      }
      else
      {
        if (tag_.approximate_solves() > 0)
        {
          //
          // y = L^{-1} b through Jacobi iteration y_{k+1} = (I - D^{-1}L)y_k + D^{-1}x
          //
          b_ = vec; //Note that the diagonal of L is unity by definition!
          x_k_ = b_;
          for (unsigned int i=0; i<tag_.approximate_solves(); ++i)
          {
            vec = viennacl::linalg::prod(L_, x_k_);
            x_k_ = b_ - vec;
          }

          //
          // x = U^{-1} y through Jacobi iteration x_{k+1} = (I - D^{-1}U)x_k + D^{-1}b
          //
          b_ = viennacl::linalg::element_div(x_k_, multifrontal_U_diagonal_);
          x_k_ = b_; // x_1 if x_0 \equiv 0
          for (unsigned int i=0; i<tag_.approximate_solves(); ++i)
          {
            vec = viennacl::linalg::prod(U_, x_k_);
            vec = viennacl::linalg::element_div(vec, multifrontal_U_diagonal_);
            vec = x_k_ - vec;
            x_k_ = vec + b_;
          }

          // return result:
          vec = x_k_;
        }
        else
        {
          viennacl::context host_context(viennacl::MAIN_MEMORY);
          viennacl::context old_context = viennacl::traits::context(vec);
          viennacl::switch_memory_context(vec, host_context);
          viennacl::linalg::inplace_solve(L_, vec, unit_lower_tag());
          viennacl::linalg::inplace_solve(U_, vec, upper_tag());
          viennacl::switch_memory_context(vec, old_context);
        }

      }
    }
    else //apply ILUT directly:
    {
      if (tag_.approximate_solves() > 0) // apply ILUT approximately (truncated Neumann series, relaxation)
      {
        //
        // y = L^{-1} b through Jacobi iteration y_{k+1} = (I - D^{-1}L)y_k + D^{-1}x
        //
        b_ = vec; //b_ = viennacl::linalg::element_div(vec, diag_L_);
        x_k_ = b_;
        for (unsigned int i=0; i<3; ++i)
        {
          vec = viennacl::linalg::prod(L_, x_k_);
          x_k_ = b_ - vec;
        }

        //
        // x = U^{-1} y through Jacobi iteration x_{k+1} = (I - D^{-1}U)x_k + D^{-1}b
        //
        b_ = x_k_; b_ = viennacl::linalg::element_div(x_k_, multifrontal_U_diagonal_);
        x_k_ = b_; // x_1 if x_0 \equiv 0
        for (unsigned int i=0; i<3; ++i)
        {
          vec = viennacl::linalg::prod(U_, x_k_);
          vec = viennacl::linalg::element_div(vec, multifrontal_U_diagonal_);
          vec = x_k_ - vec;
          x_k_ = vec + b_;
        }

        // return result:
        vec = x_k_;
      }
      else
      {
        viennacl::linalg::inplace_solve(L_, vec, unit_lower_tag());
        viennacl::linalg::inplace_solve(U_, vec, upper_tag());
      }
    }
  }

private:
  void init(MatrixType const & mat)
  {
    viennacl::context host_context(viennacl::MAIN_MEMORY);
    viennacl::switch_memory_context(L_, host_context);
    viennacl::switch_memory_context(U_, host_context);

    if (viennacl::traits::context(mat).memory_type() == viennacl::MAIN_MEMORY)
    {
      viennacl::linalg::precondition(mat, L_, U_, tag_);
    }
    else //we need to copy to CPU
    {
      viennacl::compressed_matrix<NumericT> cpu_mat(mat.size1(), mat.size2(), viennacl::traits::context(mat));
      viennacl::switch_memory_context(cpu_mat, host_context);

      cpu_mat = mat;

      viennacl::linalg::precondition(cpu_mat, L_, U_, tag_);
    }

    if (tag_.approximate_solves() > 0)
    {
      viennacl::switch_memory_context(multifrontal_U_diagonal_, host_context);
      multifrontal_U_diagonal_.resize(U_.size1(), false);
      host_based::detail::row_info(U_, multifrontal_U_diagonal_, viennacl::linalg::detail::SPARSE_ROW_DIAGONAL);
      viennacl::switch_memory_context(multifrontal_U_diagonal_, viennacl::traits::context(mat));

      L_.generate_row_block_information();
      U_.generate_row_block_information();
      viennacl::switch_memory_context(L_, viennacl::traits::context(mat));
      viennacl::switch_memory_context(U_, viennacl::traits::context(mat));
      viennacl::switch_memory_context(b_, viennacl::traits::context(mat));
      viennacl::switch_memory_context(x_k_, viennacl::traits::context(mat));
    }

    if (!tag_.use_level_scheduling())
      return;

    //
    // multifrontal part:
    //

    viennacl::switch_memory_context(multifrontal_U_diagonal_, host_context);
    multifrontal_U_diagonal_.resize(U_.size1(), false);
    host_based::detail::row_info(U_, multifrontal_U_diagonal_, viennacl::linalg::detail::SPARSE_ROW_DIAGONAL);

    detail::level_scheduling_setup_L(L_,
                                     multifrontal_U_diagonal_, //dummy
                                     multifrontal_L_row_index_arrays_,
                                     multifrontal_L_row_buffers_,
                                     multifrontal_L_col_buffers_,
                                     multifrontal_L_element_buffers_,
                                     multifrontal_L_row_elimination_num_list_);


    detail::level_scheduling_setup_U(U_,
                                     multifrontal_U_diagonal_,
                                     multifrontal_U_row_index_arrays_,
                                     multifrontal_U_row_buffers_,
                                     multifrontal_U_col_buffers_,
                                     multifrontal_U_element_buffers_,
                                     multifrontal_U_row_elimination_num_list_);

    //
    // Bring to device if necessary:
    //

    // L:

    for (typename std::list< viennacl::backend::mem_handle >::iterator it  = multifrontal_L_row_index_arrays_.begin();
                                                                       it != multifrontal_L_row_index_arrays_.end();
                                                                     ++it)
      viennacl::backend::switch_memory_context<unsigned int>(*it, viennacl::traits::context(mat));

    for (typename std::list< viennacl::backend::mem_handle >::iterator it  = multifrontal_L_row_buffers_.begin();
                                                                       it != multifrontal_L_row_buffers_.end();
                                                                     ++it)
      viennacl::backend::switch_memory_context<unsigned int>(*it, viennacl::traits::context(mat));

    for (typename std::list< viennacl::backend::mem_handle >::iterator it  = multifrontal_L_col_buffers_.begin();
                                                                       it != multifrontal_L_col_buffers_.end();
                                                                     ++it)
      viennacl::backend::switch_memory_context<unsigned int>(*it, viennacl::traits::context(mat));

    for (typename std::list< viennacl::backend::mem_handle >::iterator it  = multifrontal_L_element_buffers_.begin();
                                                                       it != multifrontal_L_element_buffers_.end();
                                                                     ++it)
      viennacl::backend::switch_memory_context<NumericT>(*it, viennacl::traits::context(mat));


    // U:

    viennacl::switch_memory_context(multifrontal_U_diagonal_, viennacl::traits::context(mat));

    for (typename std::list< viennacl::backend::mem_handle >::iterator it  = multifrontal_U_row_index_arrays_.begin();
                                                                       it != multifrontal_U_row_index_arrays_.end();
                                                                     ++it)
      viennacl::backend::switch_memory_context<unsigned int>(*it, viennacl::traits::context(mat));

    for (typename std::list< viennacl::backend::mem_handle >::iterator it  = multifrontal_U_row_buffers_.begin();
                                                                       it != multifrontal_U_row_buffers_.end();
                                                                     ++it)
      viennacl::backend::switch_memory_context<unsigned int>(*it, viennacl::traits::context(mat));

    for (typename std::list< viennacl::backend::mem_handle >::iterator it  = multifrontal_U_col_buffers_.begin();
                                                                       it != multifrontal_U_col_buffers_.end();
                                                                     ++it)
      viennacl::backend::switch_memory_context<unsigned int>(*it, viennacl::traits::context(mat));

    for (typename std::list< viennacl::backend::mem_handle >::iterator it  = multifrontal_U_element_buffers_.begin();
                                                                       it != multifrontal_U_element_buffers_.end();
                                                                     ++it)
      viennacl::backend::switch_memory_context<NumericT>(*it, viennacl::traits::context(mat));


  }

  ilut_tag tag_;
  viennacl::compressed_matrix<NumericT> L_;
  viennacl::compressed_matrix<NumericT> U_;

  std::list<viennacl::backend::mem_handle> multifrontal_L_row_index_arrays_;
  std::list<viennacl::backend::mem_handle> multifrontal_L_row_buffers_;
  std::list<viennacl::backend::mem_handle> multifrontal_L_col_buffers_;
  std::list<viennacl::backend::mem_handle> multifrontal_L_element_buffers_;
  std::list<vcl_size_t > multifrontal_L_row_elimination_num_list_;

  viennacl::vector<NumericT> multifrontal_U_diagonal_;
  std::list<viennacl::backend::mem_handle> multifrontal_U_row_index_arrays_;
  std::list<viennacl::backend::mem_handle> multifrontal_U_row_buffers_;
  std::list<viennacl::backend::mem_handle> multifrontal_U_col_buffers_;
  std::list<viennacl::backend::mem_handle> multifrontal_U_element_buffers_;
  std::list<vcl_size_t > multifrontal_U_row_elimination_num_list_;

  mutable viennacl::vector<NumericT>      x_k_;
  mutable viennacl::vector<NumericT>      b_;
};

} // namespace linalg
} // namespace viennacl




#endif



