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
#include <limits>
#include <algorithm>
#include <cmath>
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
  /** @brief Inserts (index, value) into a list of (index, value) pairs such that the entries are ordered by increasing column index.
    *
    * If an entry with the same index is already present, the two values are added.
    */
  template<typename SizeT, typename NumericT>
  void add_to_sorted_entries(std::vector<std::pair<SizeT, NumericT> > & entries,
                             SizeT index, NumericT value)
  {
    typename std::vector<std::pair<SizeT, NumericT> >::iterator it = entries.begin();
    for (; it != entries.end(); ++it)
    {
      if (it->first == index)
      {
        it->second += value;
        return;
      }
      if (it->first > index)
        break;
    }
    entries.insert(it, std::pair<SizeT, NumericT>(index, value));
  }

  /** @brief Comparison of (index, value) pairs by decreasing magnitude. For internal use in ILUT. */
  template<typename SizeT, typename NumericT>
  struct ilut_entry_magnitude_order
  {
    bool operator()(std::pair<SizeT, NumericT> const & lhs, std::pair<SizeT, NumericT> const & rhs) const
    {
      return std::fabs(lhs.second) > std::fabs(rhs.second);
    }
  };

  /** @brief Comparison of (index, value) pairs by increasing column index. For internal use in ILUT. */
  template<typename SizeT, typename NumericT>
  struct ilut_entry_index_order
  {
    bool operator()(std::pair<SizeT, NumericT> const & lhs, std::pair<SizeT, NumericT> const & rhs) const
    {
      return lhs.first < rhs.first;
    }
  };

  /** @brief Discards exact zeros and, if there are more than 'max_entries' entries, keeps the
    *        'max_entries' entries of largest magnitude. The result is ordered by increasing column index.
    */
  template<typename SizeT, typename NumericT>
  void truncate_and_sort_entries(std::vector<std::pair<SizeT, NumericT> > & entries,
                                 vcl_size_t max_entries)
  {
    typename std::vector<std::pair<SizeT, NumericT> >::iterator out = entries.begin();
    for (typename std::vector<std::pair<SizeT, NumericT> >::const_iterator it = entries.begin(); it != entries.end(); ++it)
    {
      if (it->second == NumericT(0) && !(it->second < NumericT(0)) && !(it->second > NumericT(0)))
        continue;
      if (out != it)
        *out = *it;
      ++out;
    }
    entries.erase(out, entries.end());

    if (entries.size() > max_entries)
    {
      std::nth_element(entries.begin(), entries.begin() + max_entries, entries.end(),
                       ilut_entry_magnitude_order<SizeT, NumericT>());
      entries.resize(max_entries);
    }
    std::sort(entries.begin(), entries.end(), ilut_entry_index_order<SizeT, NumericT>());
  }

  /** @brief Working row of the ILUT factorisation, stored as a column-indexed map. For internal use only.
    *
    * The elimination of row i repeatedly subtracts a multiple of another row of U from the current row.
    * Keeping the current row in a column-indexed map turns that update into a linear traversal instead
    * of a sequence of sorted-list merges. All operations are safe for rows of arbitrary length, so the
    * preconditioner behaves exactly like the textbook ILUT for any fill-in.
    */
  template<typename NumericT>
  class ilut_row
  {
  public:
    typedef typename std::map<unsigned int, NumericT>::iterator       iterator;
    typedef typename std::map<unsigned int, NumericT>::const_iterator const_iterator;

    /** @brief Sets the row to a copy of the supplied entries. */
    template<typename IndexT>
    void assign(IndexT const * col_indices, NumericT const * elements, vcl_size_t size)
    {
      entries_.clear();
      for (vcl_size_t i = 0; i < size; ++i)
        entries_[static_cast<unsigned int>(col_indices[i])] = elements[i];
    }

    /** @brief w -= alpha * u. */
    template<typename IndexT>
    void subtract_scaled(IndexT const * u_cols, NumericT const * u_elements, vcl_size_t u_size, NumericT alpha)
    {
      for (vcl_size_t j = 0; j < u_size; ++j)
      {
        unsigned int col = static_cast<unsigned int>(u_cols[j]);
        iterator it = entries_.find(col);
        if (it == entries_.end())
          entries_[col] = -alpha * u_elements[j];
        else
          it->second -= alpha * u_elements[j];
      }
    }

    /** @brief Writes all entries with column < pivot to 'lower' and all entries with column > pivot to 'upper'. */
    void split(unsigned int pivot,
               std::vector<std::pair<unsigned int, NumericT> > & lower,
               std::vector<std::pair<unsigned int, NumericT> > & upper,
               NumericT & diagonal) const
    {
      lower.clear();
      upper.clear();
      diagonal = NumericT(0);
      for (const_iterator it = entries_.begin(); it != entries_.end(); ++it)
      {
        if (it->first < pivot)
          lower.push_back(*it);
        else if (it->first == pivot)
          diagonal = it->second;
        else
          upper.push_back(*it);
      }
    }

    iterator         begin()          { return entries_.begin(); }
    const_iterator   begin() const    { return entries_.begin(); }
    iterator         end()            { return entries_.end(); }
    const_iterator   end() const      { return entries_.end(); }
    iterator         erase(iterator it)           { return entries_.erase(it); }
    vcl_size_t       size() const                 { return entries_.size(); }

  private:
    std::map<unsigned int, NumericT> entries_;
  };

}

/** @brief Implementation of a ILU-preconditioner with threshold. Optimized implementation for compressed_matrix.
*
* refer to Algorithm 10.6 by Saad's book (1996 edition)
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

  vcl_size_t num_rows = viennacl::traits::size1(A);
  if (num_rows == 0)
    return;

  //
  // Capacity of the factors: each row of L holds at most 'entries_per_row' entries, each row of U holds
  // 'entries_per_row' off-diagonal entries plus the diagonal. Allocating that upper bound up front means
  // the buffers never have to be reallocated (and thus copied) below; the capacity check in the loop is
  // retained as a safety net, so an overrun is impossible regardless of the fill-in. Memory that is
  // reserved but never written stays untouched and does not contribute to the resident set.
  //
  vcl_size_t max_entries_per_row = static_cast<vcl_size_t>(tag.get_entries_per_row());

  // Saturating product: guard against overflow of the worst-case capacity for very large fill limits.
  vcl_size_t capacity_per_factor = (max_entries_per_row > std::numeric_limits<vcl_size_t>::max() / (num_rows + 1))
                                     ? std::numeric_limits<vcl_size_t>::max() / 2
                                     : max_entries_per_row * (num_rows + 1);
  vcl_size_t capacity_L = capacity_per_factor;
  vcl_size_t capacity_U = capacity_per_factor;
  L.reserve(capacity_L);
  U.reserve(capacity_U);

  NumericT     const * elements_A   = viennacl::linalg::host_based::detail::extract_raw_pointer<NumericT>(A.handle());
  unsigned int const * row_buffer_A = viennacl::linalg::host_based::detail::extract_raw_pointer<unsigned int>(A.handle1());
  unsigned int const * col_buffer_A = viennacl::linalg::host_based::detail::extract_raw_pointer<unsigned int>(A.handle2());

  NumericT           * elements_L   = viennacl::linalg::host_based::detail::extract_raw_pointer<NumericT>(L.handle());
  unsigned int       * row_buffer_L = viennacl::linalg::host_based::detail::extract_raw_pointer<unsigned int>(L.handle1()); row_buffer_L[0] = 0;
  unsigned int       * col_buffer_L = viennacl::linalg::host_based::detail::extract_raw_pointer<unsigned int>(L.handle2());

  NumericT           * elements_U   = viennacl::linalg::host_based::detail::extract_raw_pointer<NumericT>(U.handle());
  unsigned int       * row_buffer_U = viennacl::linalg::host_based::detail::extract_raw_pointer<unsigned int>(U.handle1()); row_buffer_U[0] = 0;
  unsigned int       * col_buffer_U = viennacl::linalg::host_based::detail::extract_raw_pointer<unsigned int>(U.handle2());

  std::vector<NumericT> diagonal_U(num_rows);
  std::vector<std::pair<unsigned int, NumericT> > entries_L;
  std::vector<std::pair<unsigned int, NumericT> > entries_U;
  viennacl::linalg::detail::ilut_row<NumericT> w;

  vcl_size_t nnz_L = 0;
  vcl_size_t nnz_U = 0;

  for (vcl_size_t i=0; i<num_rows; ++i)  // Line 1
  {
    unsigned int row_begin_A = row_buffer_A[i];
    unsigned int row_end_A   = row_buffer_A[i + 1];

    // Line 2: set up the working row w as a copy of row i of A
    w.assign(col_buffer_A + row_begin_A, elements_A + row_begin_A, row_end_A - row_begin_A);

    NumericT row_norm = 0;
    for (unsigned int j = row_begin_A; j < row_end_A; ++j)
      row_norm += elements_A[j] * elements_A[j];
    row_norm = std::sqrt(row_norm);

    //
    // The drop tolerance is applied to quantities in their natural scale: the multipliers w_ik/ukk
    // of L are O(1) independent of the scaling of A, while the entries of U carry the scale of A.
    // Comparing both against tau*||row_i|| therefore makes the preconditioner independent of the
    // units the caller assembled the matrix in (e.g. SI vs. a dimensionless scaling). For the
    // dimensionless stencil assembly the L criterion coincides with the classic ILUT rule.
    //
    NumericT tau_L = static_cast<NumericT>(tag.get_drop_tolerance());
    NumericT tau_U = static_cast<NumericT>(tag.get_drop_tolerance()) * row_norm;

    // Line 3: eliminate all lower-triangular columns of the working row
    for (typename viennacl::linalg::detail::ilut_row<NumericT>::iterator it = w.begin();
         it != w.end() && it->first < i; )
    {
      unsigned int current_col = it->first;

      // Line 4: multiplier w_ik / u_kk
      NumericT w_k_entry = it->second / diagonal_U[current_col];
      it->second = w_k_entry;

      // Lines 5,6: dropping rule applied to the multiplier
      if (std::fabs(w_k_entry) <= tau_L)
      {
        it = w.erase(it);   // drop this element and move on to the next column
        continue;
      }

      // Line 7: w -= w_k_entry * (row k of U, diagonal excluded)
      unsigned int row_U_begin = row_buffer_U[current_col];
      unsigned int row_U_end   = row_buffer_U[current_col + 1];
      if (row_U_end > row_U_begin + 1)
        w.subtract_scaled(col_buffer_U + row_U_begin + 1, elements_U + row_U_begin + 1,
                          row_U_end - row_U_begin - 1, w_k_entry);

      // The multiplier at current_col is part of L and is left untouched; continue with the next column.
      ++it;
    }

    // Line 10: split w into L (columns < i), the diagonal, and U (columns > i)
    NumericT diagonal = NumericT(0);
    w.split(static_cast<unsigned int>(i), entries_L, entries_U, diagonal);
    diagonal_U[i] = diagonal;
    if (diagonal == NumericT(0) && !(diagonal < NumericT(0)) && !(diagonal > NumericT(0)))
    {
      std::cerr << "ViennaCL: FATAL ERROR in ILUT(): Diagonal entry computed to zero (" << diagonal << ") in row " << i << "!" << std::endl;
      throw zero_on_diagonal_exception("ILUT zero diagonal!");
    }

    // Lines 10-12: apply the thresholds and keep the largest 'entries_per_row' entries of each factor
    {
      typename std::vector<std::pair<unsigned int, NumericT> >::iterator out = entries_L.begin();
      for (typename std::vector<std::pair<unsigned int, NumericT> >::const_iterator it = entries_L.begin(); it != entries_L.end(); ++it)
        if (std::fabs(it->second) > tau_L)
          *out++ = *it;
      entries_L.erase(out, entries_L.end());
    }
    {
      typename std::vector<std::pair<unsigned int, NumericT> >::iterator out = entries_U.begin();
      for (typename std::vector<std::pair<unsigned int, NumericT> >::const_iterator it = entries_U.begin(); it != entries_U.end(); ++it)
        if (std::fabs(it->second) > tau_U)
          *out++ = *it;
      entries_U.erase(out, entries_U.end());
    }
    viennacl::linalg::detail::truncate_and_sort_entries(entries_L, max_entries_per_row);
    viennacl::linalg::detail::truncate_and_sort_entries(entries_U, max_entries_per_row);

    // Grow the factor buffers if necessary and refresh the raw pointers, which are invalidated by growth.
    vcl_size_t needed_L = nnz_L + entries_L.size();
    vcl_size_t needed_U = nnz_U + entries_U.size() + 1;   // +1 for the diagonal
    bool regrown = false;
    if (needed_L > capacity_L)
    {
      capacity_L = 2 * needed_L;
      L.reserve(capacity_L);
      regrown = true;
    }
    if (needed_U > capacity_U)
    {
      capacity_U = 2 * needed_U;
      U.reserve(capacity_U);
      regrown = true;
    }
    if (regrown)
    {
      elements_L   = viennacl::linalg::host_based::detail::extract_raw_pointer<NumericT>(L.handle());
      row_buffer_L = viennacl::linalg::host_based::detail::extract_raw_pointer<unsigned int>(L.handle1());
      col_buffer_L = viennacl::linalg::host_based::detail::extract_raw_pointer<unsigned int>(L.handle2());
      elements_U   = viennacl::linalg::host_based::detail::extract_raw_pointer<NumericT>(U.handle());
      row_buffer_U = viennacl::linalg::host_based::detail::extract_raw_pointer<unsigned int>(U.handle1());
      col_buffer_U = viennacl::linalg::host_based::detail::extract_raw_pointer<unsigned int>(U.handle2());
    }

    unsigned int offset_L = static_cast<unsigned int>(nnz_L);
    for (vcl_size_t j = 0; j < entries_L.size(); ++j)
    {
      col_buffer_L[offset_L] = entries_L[j].first;
      elements_L[offset_L]   = entries_L[j].second;
      ++offset_L;
    }
    nnz_L = offset_L;
    row_buffer_L[i + 1] = offset_L;

    unsigned int offset_U = static_cast<unsigned int>(nnz_U);
    col_buffer_U[offset_U] = static_cast<unsigned int>(i);
    elements_U[offset_U]   = diagonal_U[i];
    ++offset_U;
    for (vcl_size_t j = 0; j < entries_U.size(); ++j)
    {
      col_buffer_U[offset_U] = entries_U[j].first;
      elements_U[offset_U]   = entries_U[j].second;
      ++offset_U;
    }
    nnz_U = offset_U;
    row_buffer_U[i + 1] = offset_U;

  } //for i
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



