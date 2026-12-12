/* sparse_dot_topn/registry_topn.hpp -- zero-copy top-n matching against a
 * large name/feature registry.
 *
 * Copyright (c) 2023 ING Analytics Wholesale Banking
 * Licensed to the Apache Software Foundation (ASF) under one or more
 * contributor license agreements.  See the NOTICE file distributed with
 * this work for additional information regarding copyright ownership.
 * The ASF licenses this file to You under the Apache License, Version 2.0
 * (the "License"); you may not use this file except in compliance with
 * the License.  You may obtain a copy of the License at
 *
 *	http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#pragma once

#include <algorithm>
#include <thread>
#include <vector>

#include <sparse_dot_topn/common.hpp>
#include <sparse_dot_topn/maxheap.hpp>

namespace sdtn::core {

/**
 * \brief Top-n matching of a small query batch against a registry that stays
 *        in its native compressed layout.
 *
 * \details The registry is supplied in a *segment-per-name* layout:
 * `R_indptr[r] .. R_indptr[r+1]` are the non-zeros of registry name `r`,
 * `R_indices[p]` is its feature id and `R_data[p]` its weight. This is the
 * CSR layout of `R` with shape `(n_names, n_features)` (the direct-registry
 * calling convention) *and* the column layout of a CSC matrix `R.T` with
 * shape `(n_features, n_names)` (the `registry.T` calling convention).
 *
 * Unlike `sp_matmul_topn`, no transposed copy of the registry is materialised:
 * each query row is scattered into a dense feature vector and every registry
 * name is scored by a sequential scan of its own segment. Auxiliary memory is
 * O(n_features + top_n) per worker and therefore does not grow with the
 * registry size.
 *
 * The selection, threshold and ordering semantics mirror `sp_matmul_topn`:
 * scores must be non-zero and strictly greater than the running cutoff
 * (initialised to `threshold`); `sort_by_value == true` returns each row's
 * retained entries descending by score, otherwise ascending by column id,
 * which is the canonical CSR row order.
 *
 * \tparam eA      query weight type
 * \tparam eR      registry weight type (read without copying)
 * \tparam eAcc    accumulation / output precision (promoted when mixed)
 * \tparam idxT    index integer type
 */
template <typename eA, typename eR, typename eAcc, typename idxT, bool sort_by_value,
          iffInt<idxT> = true>
inline int registry_match_one(
    const idxT top_n,
    const idxT n_names,
    const idxT n_features,
    const eAcc threshold,
    const eA* __restrict A_data,
    const idxT* __restrict A_indptr,
    const idxT* __restrict A_indices,
    const eR* __restrict R_data,
    const idxT* __restrict R_indptr,
    const idxT* __restrict R_indices,
    std::vector<eAcc>& feature_w,
    MaxHeap<eAcc, idxT>& heap,
    eAcc* __restrict out_data,
    idxT* __restrict out_indices
) {
    const idxT q_start = A_indptr[0];
    const idxT q_end = A_indptr[1];
    for (idxT p = q_start; p < q_end; ++p) {
        feature_w[A_indices[p]] += static_cast<eAcc>(A_data[p]);
    }

    eAcc cutoff = heap.reset();
    for (idxT r = 0; r < n_names; ++r) {
        eAcc score = 0;
        const idxT rs = R_indptr[r];
        const idxT re = R_indptr[r + 1];
        for (idxT p = rs; p < re; ++p) {
            score += feature_w[R_indices[p]] * static_cast<eAcc>(R_data[p]);
        }
        if (score != static_cast<eAcc>(0) && score > cutoff) {
            cutoff = heap.push_pop(r, score);
        }
    }

    const int n_set = heap.get_n_set();
    if constexpr (sort_by_value) {
        // descending score order (ties are unordered, as elsewhere)
        heap.value_sort();
        for (int ii = 0; ii < n_set; ++ii) {
            out_indices[ii] = heap.heap[ii].idx;
            out_data[ii] = heap.heap[ii].val;
        }
    } else {
        // canonical CSR order: ascending registry column (name) id.
        // insertion_sort orders the heap slots by acceptance order, which puts
        // the real candidates (order 0..n_set-1) ahead of the untouched
        // threshold dummies (order = INT_MAX).
        heap.insertion_sort();
        std::vector<Score<eAcc, idxT>> kept;
        kept.reserve(n_set);
        for (int ii = 0; ii < n_set; ++ii) {
            kept.push_back(heap.heap[ii]);
        }
        std::sort(kept.begin(), kept.end(),
                   [](const Score<eAcc, idxT>& a, const Score<eAcc, idxT>& b) {
                       return a.idx < b.idx;
                   });
        for (int ii = 0; ii < n_set; ++ii) {
            out_indices[ii] = kept[ii].idx;
            out_data[ii] = kept[ii].val;
        }
    }

    // clear the dense feature vector for the next query row
    for (idxT p = q_start; p < q_end; ++p) {
        feature_w[A_indices[p]] = static_cast<eAcc>(0);
    }
    return n_set;
}

template <typename eA, typename eR, typename eAcc, typename idxT, bool sort_by_value,
          iffInt<idxT> = true>
inline void registry_match_topn(
    const idxT top_n,
    const idxT n_qrows,
    const idxT n_names,
    const idxT n_features,
    const eAcc threshold,
    const int n_threads,
    const eA* __restrict A_data,
    const idxT* __restrict A_indptr,
    const idxT* __restrict A_indices,
    const eR* __restrict R_data,
    const idxT* __restrict R_indptr,
    const idxT* __restrict R_indices,
    std::vector<eAcc>& C_data,
    std::vector<idxT>& C_indices,
    std::vector<idxT>& C_indptr
) {
    C_indptr.assign(n_qrows + 1, 0);
    C_data.clear();
    C_indices.clear();
    C_data.reserve(static_cast<size_t>(n_qrows) * top_n);
    C_indices.reserve(static_cast<size_t>(n_qrows) * top_n);

    if (n_threads <= 1 || n_qrows <= 1) {
        std::vector<eAcc> feature_w(n_features, static_cast<eAcc>(0));
        MaxHeap<eAcc, idxT> heap(static_cast<int>(top_n), threshold);
        std::vector<eAcc> row_data(top_n);
        std::vector<idxT> row_idx(top_n);
        idxT nnz = 0;
        for (idxT q = 0; q < n_qrows; ++q) {
            // point the per-row A slice at this query's indptr entries
            const idxT* aip = A_indptr + q;
            const int n_set = registry_match_one<eA, eR, eAcc, idxT, sort_by_value>(
                top_n, n_names, n_features, threshold,
                A_data, aip, A_indices, R_data, R_indptr, R_indices,
                feature_w, heap, row_data.data(), row_idx.data());
            for (int ii = 0; ii < n_set; ++ii) {
                C_data.push_back(row_data[ii]);
                C_indices.push_back(row_idx[ii]);
            }
            nnz += static_cast<idxT>(n_set);
            C_indptr[q + 1] = nnz;
        }
        return;
    }

    // Parallel across independent query rows. Each worker owns its dense
    // feature vector, heap and per-row output slot; results are compacted
    // afterwards exactly like the OpenMP top-n kernel.
    const int nworkers = std::min<int>(n_threads, static_cast<int>(n_qrows));
    std::vector<std::vector<eAcc>> out_data(n_qrows);
    std::vector<std::vector<idxT>> out_idx(n_qrows);
    std::vector<int> row_nset(n_qrows, 0);

    auto worker = [&](idxT q0, idxT q1) {
        std::vector<eAcc> feature_w(n_features, static_cast<eAcc>(0));
        MaxHeap<eAcc, idxT> heap(static_cast<int>(top_n), threshold);
        std::vector<eAcc> row_data(top_n);
        std::vector<idxT> row_idx(top_n);
        for (idxT q = q0; q < q1; ++q) {
            const idxT* aip = A_indptr + q;
            const int n_set = registry_match_one<eA, eR, eAcc, idxT, sort_by_value>(
                top_n, n_names, n_features, threshold,
                A_data, aip, A_indices, R_data, R_indptr, R_indices,
                feature_w, heap, row_data.data(), row_idx.data());
            row_nset[q] = n_set;
            out_data[q].assign(row_data.data(), row_data.data() + n_set);
            out_idx[q].assign(row_idx.data(), row_idx.data() + n_set);
        }
    };

    std::vector<std::thread> threads;
    threads.reserve(nworkers);
    const idxT block = (n_qrows + nworkers - 1) / nworkers;
    for (int t = 0; t < nworkers; ++t) {
        idxT q0 = static_cast<idxT>(t) * block;
        idxT q1 = std::min<idxT>(n_qrows, q0 + block);
        if (q0 >= q1) break;
        threads.emplace_back(worker, q0, q1);
    }
    for (auto& th : threads) th.join();

    idxT nnz = 0;
    for (idxT q = 0; q < n_qrows; ++q) {
        C_indptr[q] = nnz;
        for (int ii = 0; ii < row_nset[q]; ++ii) {
            C_data.push_back(out_data[q][ii]);
            C_indices.push_back(out_idx[q][ii]);
            nnz++;
        }
    }
    C_indptr[n_qrows] = nnz;
}

}  // namespace sdtn::core
