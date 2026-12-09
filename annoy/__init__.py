# Copyright (c) 2013 Spotify AB
#
# Licensed under the Apache License, Version 2.0 (the "License"); you may not
# use this file except in compliance with the License. You may obtain a copy of
# the License at
#
# http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS, WITHOUT
# WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied. See the
# License for the specific language governing permissions and limitations under
# the License.

# This module is a thin wrapper around the underlying C++ module.
from .annoylib import Annoy


class AnnoyIndex(Annoy):
    def get_nns_by_vectors(self, vectors, n, search_k=-1, include_distances=False):
        """Batch version of :meth:`get_nns_by_vector`.

        ``vectors`` is a 2-d array-like of shape ``(m, f)`` (numpy array or a
        list of lists). Returns an ``(m, n)`` ``int32`` numpy array of item ids,
        where row ``r`` equals ``get_nns_by_vector(vectors[r], n, search_k)``
        padded with ``-1`` when fewer than ``n`` items are found. With
        ``include_distances=True`` returns ``(ids, distances)``; ``distances`` is
        an ``(m, n)`` ``float32`` array padded with ``inf``.
        """
        import numpy as np
        res = self._get_nns_by_vectors(vectors, n, search_k, include_distances)
        if include_distances:
            ids, dists = res
            return (np.array(ids, dtype=np.int32).reshape(-1, n),
                    np.array(dists, dtype=np.float32).reshape(-1, n))
        return np.array(res, dtype=np.int32).reshape(-1, n)
