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

import numpy
import pytest

from annoy import AnnoyIndex


def _index(metric, f=10, n_items=500, n_trees=10):
    rng = numpy.random.RandomState(42)
    i = AnnoyIndex(f, metric)
    for j in range(n_items):
        i.add_item(j, rng.normal(size=f).tolist())
    i.build(n_trees)
    return i, rng


@pytest.mark.parametrize("metric", ["angular", "euclidean", "manhattan", "dot", "hamming"])
def test_batch_matches_single(metric):
    i, rng = _index(metric)
    qs = rng.normal(size=(50, 10)).astype(numpy.float32)
    if metric == "hamming":
        qs = (qs > 0).astype(numpy.float32)
    ids, dists = i.get_nns_by_vectors(qs, 7, include_distances=True)
    assert ids.shape == (50, 7) and dists.shape == (50, 7)
    for r in range(len(qs)):
        exp_ids, exp_d = i.get_nns_by_vector(qs[r], 7, include_distances=True)
        assert ids[r].tolist() == exp_ids
        assert numpy.allclose(dists[r], exp_d)


def test_batch_list_input_and_padding():
    i, _ = _index("angular", n_items=5, n_trees=2)
    ids = i.get_nns_by_vectors([[0.5] * 10, [-1.0] * 10], 8)
    assert ids.dtype == numpy.int32 and ids.shape == (2, 8)
    assert (ids[:, 5:] == -1).all()


def test_batch_wrong_length():
    i, _ = _index("angular")
    with pytest.raises(IndexError):
        i.get_nns_by_vectors(numpy.zeros((3, 9), dtype=numpy.float32), 5)
