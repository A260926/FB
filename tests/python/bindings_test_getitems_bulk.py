"""Regression tests for the bulk ``Index.get_items`` retrieval path.

Covers the two-stage recall fetch optimized in ``bindings.cpp``:

* a 2-D label matrix (as returned by ``knn_query``) is flattened in C order and
  yields one vector per candidate, identical to flattening by hand;
* bit-exact retrieval for l2 / ip / cosine, >32-bit labels, Python lists and
  every integer numpy dtype, repeated labels;
* updates, deletions, replacement of deleted slots and save/load + pickle;
* the historical ``return_type="list"`` output shape and the scalar / missing /
  deleted-label exception types and messages.
"""

import os
import pickle
import tempfile
import unittest

import numpy as np

import hnswlib


DIM = 16
N = 500
BIG_LABEL = 1 << 40


def build_index(space="l2", dim=DIM, n=N, max_elements=None,
                allow_replace_deleted=False, seed=0, ef=64):
    rng = np.random.default_rng(seed)
    data = rng.standard_normal((n, dim)).astype(np.float32)
    index = hnswlib.Index(space=space, dim=dim)
    index.init_index(
        max_elements=max_elements if max_elements is not None else n,
        M=16, ef_construction=100, random_seed=1,
        allow_replace_deleted=allow_replace_deleted)
    index.set_ef(ef)
    return index, data


def normalize_float32_sequential(data):
    """Match Index::normalize_vector's sequential float32 accumulation."""
    out = np.empty_like(data, dtype=np.float32)
    for i in range(data.shape[0]):
        norm = np.float32(0.0)
        for d in range(data.shape[1]):
            prod = np.float32(np.float32(data[i, d]) * np.float32(data[i, d]))
            norm = np.float32(norm + prod)
        inv = np.float32(
            np.float32(1.0) / np.float32(np.sqrt(norm) + np.float32(1e-30)))
        for d in range(data.shape[1]):
            out[i, d] = np.float32(np.float32(data[i, d]) * inv)
    return out


class GetItemsBulkTest(unittest.TestCase):
    def test_2d_matrix_equals_manual_flatten(self):
        for space in ("l2", "ip", "cosine"):
            with self.subTest(space=space):
                index, data = build_index(space=space, seed=1)
                labels = np.arange(N, dtype=np.uint64)
                index.add_items(data, labels)
                stored = normalize_float32_sequential(data) if space == "cosine" else data

                rng = np.random.default_rng(42)
                mat = rng.integers(0, N, size=(20, 8)).astype(np.uint64)
                flat_c = np.ascontiguousarray(mat.reshape(-1))

                from_matrix = index.get_items(mat)
                from_flat = index.get_items(flat_c)
                from_reshape = index.get_items(mat.reshape(-1))
                from_nested_list = index.get_items(mat.tolist())
                from_fortran = index.get_items(np.asfortranarray(mat))

                self.assertEqual(from_matrix.shape, (mat.size, DIM))
                self.assertEqual(from_matrix.dtype, np.float32)
                np.testing.assert_array_equal(from_matrix, from_flat)
                np.testing.assert_array_equal(from_matrix, from_reshape)
                np.testing.assert_array_equal(from_matrix, from_nested_list)
                np.testing.assert_array_equal(from_matrix, from_fortran)

                expected = stored[flat_c.astype(np.intp)]
                if space == "cosine":
                    np.testing.assert_allclose(from_matrix, expected, rtol=1e-6, atol=1e-7)
                else:
                    np.testing.assert_array_equal(from_matrix, expected)

    def test_2d_matrix_from_knn_query(self):
        index, data = build_index(space="l2", seed=2)
        labels = np.arange(N, dtype=np.uint64)
        index.add_items(data, labels)

        rng = np.random.default_rng(7)
        queries = rng.standard_normal((50, DIM)).astype(np.float32)
        lab2d, _ = index.knn_query(queries, k=8)
        self.assertEqual(lab2d.ndim, 2)
        self.assertEqual(lab2d.shape, (50, 8))

        vectors = index.get_items(lab2d)
        flat = lab2d.reshape(-1)
        self.assertEqual(vectors.shape, (lab2d.size, DIM))
        np.testing.assert_array_equal(vectors, index.get_items(flat))
        np.testing.assert_array_equal(vectors, data[flat.astype(np.intp)])

    def test_big_labels_and_integer_dtypes(self):
        dim = 8
        n = 64
        index, data = build_index(space="l2", dim=dim, n=n, seed=3)
        big_labels = (BIG_LABEL + np.arange(n, dtype=np.uint64)).astype(np.uint64)
        index.add_items(data, big_labels)

        # Plain Python list of >32-bit labels.
        py_ids = [int(BIG_LABEL + i) for i in range(20)]
        out = index.get_items(py_ids)
        self.assertEqual(out.shape, (20, dim))
        np.testing.assert_array_equal(out, data[:20])

        # Various integer numpy dtypes that can represent the labels.
        for dtype in (np.uint64, np.int64):
            ids = (BIG_LABEL + np.arange(10, dtype=np.int64)).astype(dtype)
            out = index.get_items(ids)
            np.testing.assert_array_equal(out, data[:10])

        # Every narrow integer dtype on a normal 0..n-1 label index.
        small_index, small_data = build_index(dim=dim, n=n, seed=4)
        small_index.add_items(small_data)
        for dtype, hi in ((np.int8, 40), (np.uint8, 60), (np.int16, n),
                          (np.uint16, n), (np.int32, n), (np.int64, n),
                          (np.uint32, n), (np.uint64, n)):
            ids = np.arange(hi, dtype=dtype)
            out = small_index.get_items(ids)
            np.testing.assert_array_equal(out, small_data[ids.astype(np.intp)])

    def test_duplicate_labels_keep_order_and_repetition(self):
        index, data = build_index(seed=5)
        index.add_items(data)
        ids = [3, 1, 3, 0, 1, 3, 2, 0]
        out = index.get_items(ids)
        self.assertEqual(out.shape, (len(ids), DIM))
        np.testing.assert_array_equal(out, data[np.asarray(ids)])

        mat = np.asarray([[0, 1, 0], [2, 3, 2], [1, 0, 1]], dtype=np.uint64)
        out_mat = index.get_items(mat)
        np.testing.assert_array_equal(out_mat, data[mat.reshape(-1)])

    def test_list_return_type(self):
        index, data = build_index(seed=6)
        index.add_items(data)
        ids = [0, 1, 2]

        listed = index.get_items(ids, return_type="list")
        self.assertIsInstance(listed, list)
        self.assertEqual(len(listed), 3)
        for row in listed:
            self.assertIsInstance(row, list)
            self.assertEqual(len(row), DIM)
            self.assertTrue(all(isinstance(v, float) for v in row))

        as_array = np.asarray(listed, dtype=np.float32)
        np.testing.assert_array_equal(as_array, index.get_items(ids))
        np.testing.assert_array_equal(as_array, data[ids])

        with self.assertRaises(ValueError):
            index.get_items(ids, return_type="bogus")

    def test_scalar_input_keeps_value_error(self):
        index, _ = build_index(seed=7)
        index.add_items(np.random.default_rng(0).standard_normal((N, DIM)).astype(np.float32))
        message = "get_items accepts a list of indices and returns a list of vectors"
        for scalar in (5, np.int64(5), np.uint64(5), np.array(5)):
            with self.subTest(scalar=type(scalar).__name__):
                with self.assertRaises(ValueError) as cm:
                    index.get_items(scalar)
                self.assertEqual(str(cm.exception), message)

    def test_missing_and_deleted_labels(self):
        index, data = build_index(seed=8)
        index.add_items(data)

        with self.assertRaises(RuntimeError) as cm:
            index.get_items([N + 123])
        self.assertEqual(str(cm.exception), "Label not found")

        with self.assertRaises(RuntimeError) as cm:
            index.get_items([0, N + 1, 1])
        self.assertEqual(str(cm.exception), "Label not found")

        index.mark_deleted(3)
        with self.assertRaises(RuntimeError) as cm:
            index.get_items([3])
        self.assertEqual(str(cm.exception), "Label not found")
        with self.assertRaises(RuntimeError) as cm:
            index.get_items([0, 3])
        self.assertEqual(str(cm.exception), "Label not found")

        # Un-marking restores retrieval of the same stored vector.
        index.unmark_deleted(3)
        np.testing.assert_array_equal(index.get_items([3])[0], data[3])

    def test_update_and_replace_deleted(self):
        # Re-adding an existing label updates the stored vector in place.
        index, data = build_index(seed=9)
        index.add_items(data)
        updated = np.random.default_rng(11).standard_normal((N, DIM)).astype(np.float32)
        index.add_items(updated, np.arange(N))
        np.testing.assert_array_equal(index.get_items(np.arange(N)), updated)

        # Replacement of a deleted slot with replace_deleted=True.
        rindex, rdata = build_index(max_elements=N, allow_replace_deleted=True, seed=10)
        rindex.add_items(rdata)
        rindex.mark_deleted(5)
        replacement = np.random.default_rng(12).standard_normal((1, DIM)).astype(np.float32)
        rindex.add_items(replacement, ids=np.array([5]), replace_deleted=True)
        np.testing.assert_array_equal(rindex.get_items([5])[0], replacement[0])

        new_label = BIG_LABEL + 777
        rindex.mark_deleted(6)
        replacement2 = np.random.default_rng(13).standard_normal((1, DIM)).astype(np.float32)
        rindex.add_items(replacement2, ids=np.array([new_label]), replace_deleted=True)
        np.testing.assert_array_equal(rindex.get_items([new_label])[0], replacement2[0])

    def test_save_load_and_pickle(self):
        index, data = build_index(seed=14)
        labels = np.arange(N, dtype=np.uint64)
        index.add_items(data, labels)
        mat = np.random.default_rng(15).integers(0, N, size=(12, 5)).astype(np.uint64)
        expected = index.get_items(mat)

        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "index.bin")
            index.save_index(path)
            loaded = hnswlib.Index(space="l2", dim=DIM)
            loaded.load_index(path)
            loaded.set_ef(64)
            np.testing.assert_array_equal(loaded.get_items(mat), expected)

            pickled = pickle.loads(pickle.dumps(index))
            np.testing.assert_array_equal(pickled.get_items(mat), expected)

    def test_empty_input_preserves_legacy_shape(self):
        index, _ = build_index(seed=16)
        index.add_items(np.random.default_rng(17).standard_normal((N, DIM)).astype(np.float32))
        self.assertEqual(index.get_items([]).shape, (0,))
        self.assertEqual(index.get_items().shape, (0,))
        self.assertEqual(index.get_items([], return_type="list"), [])


if __name__ == "__main__":
    unittest.main()
