/* Copyright (c) 2023 ING Analytics Wholesale Banking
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

#include <nanobind/nanobind.h>
#include <nanobind/ndarray.h>
#include <nanobind/stl/optional.h>

#include <optional>
#include <utility>
#include <vector>

#include <sparse_dot_topn/common.hpp>
#include <sparse_dot_topn/registry_topn.hpp>

namespace sdtn {

namespace nb = nanobind;

namespace api {

/**
 * \brief Binding for the zero-copy registry row-scan top-n kernel.
 *
 * \tparam eA      query weight dtype
 * \tparam eR      registry weight dtype (read in place, no copy)
 * \tparam eAcc    accumulation / output dtype (promoted when eA != eR)
 * \tparam idxT    index dtype
 * \tparam sort_by_value true: descending score order; false: ascending column id
 */
template <typename eA, typename eR, typename eAcc, typename idxT, bool sort_by_value,
          core::iffInt<idxT> = true>
inline nb::tuple sp_registry_topn(
    const idxT top_n,
    const idxT n_qrows,
    const idxT n_names,
    const idxT n_features,
    std::optional<eAcc> threshold,
    const int n_threads,
    const nb_vec<eA>& A_data,
    const nb_vec<idxT>& A_indptr,
    const nb_vec<idxT>& A_indices,
    const nb_vec<eR>& R_data,
    const nb_vec<idxT>& R_indptr,
    const nb_vec<idxT>& R_indices
) {
    const eAcc local_threshold = threshold.value_or(core::no_threshold<eAcc>());
    std::vector<eAcc> C_data;
    std::vector<idxT> C_indptr;
    std::vector<idxT> C_indices;
    core::registry_match_topn<eA, eR, eAcc, idxT, sort_by_value>(
        top_n,
        n_qrows,
        n_names,
        n_features,
        local_threshold,
        n_threads,
        A_data.data(),
        A_indptr.data(),
        A_indices.data(),
        R_data.data(),
        R_indptr.data(),
        R_indices.data(),
        C_data,
        C_indices,
        C_indptr
    );
    return nb::make_tuple(
        to_nbvec<eAcc>(std::move(C_data)),
        to_nbvec<idxT>(std::move(C_indices)),
        to_nbvec<idxT>(std::move(C_indptr))
    );
}

}  // namespace api

namespace bindings {

void bind_registry_topn(nb::module_& m);

}  // namespace bindings
}  // namespace sdtn
