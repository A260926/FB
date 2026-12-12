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
#include <nanobind/nanobind.h>

#include <sparse_dot_topn/registry_topn_bindings.hpp>

namespace sdtn::bindings {

namespace nb = nanobind;
using namespace nb::literals;

template <typename eA, typename eR, typename eAcc, typename idxT, bool sort_by_value>
static void register_overload(nb::module_& m, const char* name) {
    m.def(
        name,
        &api::sp_registry_topn<eA, eR, eAcc, idxT, sort_by_value>,
        "top_n"_a,
        "n_qrows"_a,
        "n_names"_a,
        "n_features"_a,
        "threshold"_a.none(),
        "n_threads"_a,
        "A_data"_a.noconvert(),
        "A_indptr"_a.noconvert(),
        "A_indices"_a.noconvert(),
        "R_data"_a.noconvert(),
        "R_indptr"_a.noconvert(),
        "R_indices"_a.noconvert(),
        ("Zero-copy top-n matching of a small query batch against a name registry "
         "stored in its native CSR (name rows) or CSC (transposed name columns) layout.")
    );
}

void bind_registry_topn(nb::module_& m) {
    // sort=True: retained rows returned descending by score.
    register_overload<double, double, double, int32_t, true>(m, "sp_registry_topn_sorted");
    register_overload<double, float, double, int32_t, true>(m, "sp_registry_topn_sorted");
    register_overload<float, float, float, int32_t, true>(m, "sp_registry_topn_sorted");
    register_overload<double, double, double, int64_t, true>(m, "sp_registry_topn_sorted");
    register_overload<double, float, double, int64_t, true>(m, "sp_registry_topn_sorted");
    register_overload<float, float, float, int64_t, true>(m, "sp_registry_topn_sorted");

    // sort=False: retained rows returned in ascending column (registry name) order.
    register_overload<double, double, double, int32_t, false>(m, "sp_registry_topn_unsorted");
    register_overload<double, float, double, int32_t, false>(m, "sp_registry_topn_unsorted");
    register_overload<float, float, float, int32_t, false>(m, "sp_registry_topn_unsorted");
    register_overload<double, double, double, int64_t, false>(m, "sp_registry_topn_unsorted");
    register_overload<double, float, double, int64_t, false>(m, "sp_registry_topn_unsorted");
    register_overload<float, float, float, int64_t, false>(m, "sp_registry_topn_unsorted");
}

}  // namespace sdtn::bindings
