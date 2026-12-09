"""Regression tests for the fast, 2D-aware ``Index.get_items`` path.

Covers the behaviour requested for the two-stage recall hot path:

* a 2D label matrix (e.g. the ``knn_query`` result) is fetched in full and is
  exactly equivalent to flattening it row-wise first;
* Python lists/tuples of ids, numpy integer arrays of every common dtype,
  numpy integer scalars and labels wider than 32 bits;
* repeated labels inside one request;
* bit-exact vectors for l2 / ip / cosine, including update / delete /
  replace-deleted and save/load / pickle round trips;
* the historical error contract: a scalar integer raises ``ValueError`` with
  the original message, missing or deleted labels raise
  ``RuntimeError("Label not found")``, and ``return_type="list"`` still
  returns a Python list of Python lists.
"""

import os
import pickle
import tempfile
import unittest

import numpy as np

import hnswlib


def make_index(space="l2", dim=16, num_elements=2000, allow_replace_deleted=False):
    index = hnswlib.Index(space=space, dim=dim)
    index.init_index(max_elements=num_elements * 2, M=16, ef_construction=100,
                     random_seed=100, allow_replace_deleted=allow_replace_deleted)
    index.set_ef(100)
    index.set_num_threads(2)
    return index


class GetItemsBulkTest(unittest.TestCase):
    def test_2d_matrix_matches_flatten_and_stored_vectors(self):
        dim, n = 32, 2000
        rng = np.random.default_rng(0)
        data = rng.random((n, dim), dtype=np.float32)
        labels = np.arange(n, dtype=np.int64)

        p = make_index("l2", dim, n)
        p.add_items(data, labels)

        # A 2D matrix shaped like the knn_query label output.
        mat = labels[:40 * 8].reshape(40, 8).astype(np.int64)
        got_2d = p.get_items(mat)
        got_flat = p.get_items(mat.reshape(-1))

        self.assertIsInstance(got_2d, np.ndarray)
        self.assertEqual(got_2d.shape, (40 * 8, dim))
        self.assertEqual(got_2d.dtype, np.float32)
        self.assertTrue(got_2d.flags["C_CONTIGUOUS"])
        # Passing the matrix directly must equal caller-side row flattening.
        self.assertTrue(np.array_equal(got_2d, got_flat))
        # And every row must be the exact stored vector in request order.
        expected = data[mat.reshape(-1)]
        self.assertTrue(np.array_equal(got_2d, expected))

    def test_2d_from_knn_query_is_fully_fetched(self):
        dim, n = 16, 500
        rng = np.random.default_rng(1)
        data = rng.random((n, dim), dtype=np.float32)
        p = make_index("l2", dim, n)
        p.add_items(data)
        p.set_ef(50)

        queries = rng.random((20, dim), dtype=np.float32)
        knn_labels, _ = p.knn_query(queries, k=8)
        self.assertEqual(knn_labels.shape, (20, 8))

        got = p.get_items(knn_labels)
        self.assertEqual(got.shape, (20 * 8, dim))
        self.assertTrue(np.array_equal(got, p.get_items(knn_labels.reshape(-1))))

    def test_integer_dtypes_and_large_labels(self):
        dim, n = 24, 300
        rng = np.random.default_rng(2)
        data = rng.random((n, dim), dtype=np.float32)
        # Labels beyond 2^32, stored as uint64.
        big_labels = np.array([0x1_0000_0000 + i * 1_000_003 + 7 for i in range(n)],
                              dtype=np.uint64)

        p = make_index("l2", dim, n)
        p.add_items(data, big_labels)

        # 2D matrices in every 64/32-bit integer dtype that can hold the values
        # (the >2^32 labels only fit the 64-bit dtypes).
        for dtype in (np.int64, np.uint64):
            mat = big_labels[:24 * 4].reshape(24, 4).astype(dtype)
            got = p.get_items(mat)
            want = data[np.searchsorted(big_labels, mat.reshape(-1).astype(np.uint64))]
            self.assertEqual(got.shape, (24 * 4, dim))
            self.assertTrue(np.array_equal(got, want), f"dtype {dtype}")

        # A large label passed as a plain Python int and inside a Python list.
        big_id = int(big_labels[10])
        got_list = p.get_items([big_id, int(big_labels[11]), big_id])
        self.assertTrue(np.array_equal(got_list[0], data[10]))
        self.assertTrue(np.array_equal(got_list[1], data[11]))
        self.assertTrue(np.array_equal(got_list[2], data[10]))

        # Python list of numpy integer scalars (including uint64).
        scalar_ids = [np.uint64(big_labels[3]), np.int64(big_labels[4])]
        got_scalars = p.get_items(scalar_ids)
        self.assertTrue(np.array_equal(got_scalars[0], data[3]))
        self.assertTrue(np.array_equal(got_scalars[1], data[4]))

        # Small labels exercise the narrow dtypes end to end.
        small = np.arange(120, dtype=np.int64)
        ps = make_index("l2", dim, 120)
        ps.add_items(data[:120], small)
        for dtype in (np.int32, np.uint32, np.int16, np.uint16):
            ids = small[:32].astype(dtype)
            self.assertTrue(np.array_equal(ps.get_items(ids), data[:32]))

    def test_python_list_tuple_and_duplicates(self):
        dim, n = 16, 500
        rng = np.random.default_rng(3)
        data = rng.random((n, dim), dtype=np.float32)
        labels = np.arange(n, dtype=np.int64)
        p = make_index("l2", dim, n)
        p.add_items(data, labels)

        ids = [3, 7, 3, 100, 7, 0]
        got = p.get_items(ids)
        self.assertEqual(got.shape, (len(ids), dim))
        self.assertTrue(np.array_equal(got, data[np.array(ids)]))

        got_tuple = p.get_items(tuple(ids))
        self.assertTrue(np.array_equal(got_tuple, got))

        # Duplicates inside a 2D matrix are preserved row-for-row.
        mat = np.array([[1, 2, 1], [5, 2, 9]], dtype=np.int64)
        got_dup = p.get_items(mat)
        self.assertEqual(got_dup.shape, (6, dim))
        self.assertTrue(np.array_equal(got_dup, data[mat.reshape(-1)]))

    def test_none_and_empty(self):
        dim = 16
        p = make_index("l2", dim, 10)
        p.add_items(np.zeros((10, dim), dtype=np.float32), np.arange(10))

        empty = p.get_items()
        self.assertIsInstance(empty, np.ndarray)
        self.assertEqual(empty.shape, (0, dim))
        self.assertEqual(empty.dtype, np.float32)

        empty_list = p.get_items(return_type="list")
        self.assertIsInstance(empty_list, list)
        self.assertEqual(empty_list, [])

    def test_list_return_type_contract(self):
        dim, n = 16, 64
        rng = np.random.default_rng(4)
        data = rng.random((n, dim), dtype=np.float32)
        p = make_index("l2", dim, n)
        p.add_items(data, np.arange(n))

        ids = [0, 1, 2]
        result = p.get_items(ids, return_type="list")
        self.assertIsInstance(result, list)
        self.assertEqual(len(result), 3)
        self.assertTrue(all(isinstance(row, list) for row in result))
        self.assertTrue(all(isinstance(x, float) for row in result for x in row))
        self.assertTrue(np.array_equal(np.asarray(result, dtype=np.float32), data[:3]))

        # Positional return_type keeps working.
        result_pos = p.get_items(np.array(ids), "list")
        self.assertEqual(result_pos, result)

    def test_scalar_keeps_value_error_and_message(self):
        dim, n = 16, 100
        p = make_index("l2", dim, n)
        p.add_items(np.ones((n, dim), dtype=np.float32), np.arange(n))

        message = "get_items accepts a list of indices and returns a list of vectors"
        for scalar in (5, np.int64(0), np.uint64(3), np.int32(2), np.array(7)):
            with self.assertRaises(ValueError) as ctx:
                p.get_items(scalar)
            self.assertIn(message, str(ctx.exception))

    def test_missing_and_deleted_label_keeps_runtime_error(self):
        dim, n = 16, 100
        data = np.random.default_rng(5).random((n, dim), dtype=np.float32)
        p = make_index("l2", dim, n)
        p.add_items(data, np.arange(n))

        with self.assertRaises(RuntimeError) as ctx:
            p.get_items(np.array([999999], dtype=np.int64))
        self.assertEqual(str(ctx.exception), "Label not found")

        with self.assertRaises(RuntimeError):
            p.get_items([0, 1, 999999])

        p.mark_deleted(10)
        with self.assertRaises(RuntimeError) as ctx:
            p.get_items(np.array([10], dtype=np.int64))
        self.assertEqual(str(ctx.exception), "Label not found")

        # A batch mixing valid and deleted labels raises the same error.
        with self.assertRaises(RuntimeError):
            p.get_items([0, 10, 11])

        p.unmark_deleted(10)
        self.assertTrue(np.array_equal(p.get_items([10])[0], data[10]))

    def test_spaces_return_stored_vectors_bit_exact(self):
        dim, n = 32, 400
        rng = np.random.default_rng(6)
        raw = rng.random((n, dim), dtype=np.float32)
        labels = np.arange(n, dtype=np.int64)

        for space in ("l2", "ip", "cosine"):
            p = make_index(space, dim, n)
            p.add_items(raw, labels)  # cosine normalizes inside add_items

            mat = labels[:50].reshape(10, 5)
            got = p.get_items(mat)
            self.assertEqual(got.shape, (50, dim))
            # 2D direct fetch must be bit-identical to the flattened 1D fetch
            # for every space (the retrieval itself is a raw byte copy).
            self.assertTrue(np.array_equal(got, p.get_items(mat.reshape(-1))))

            if space == "l2":
                expected = raw[:50]
                self.assertTrue(np.array_equal(got, expected), f"space={space}")
            elif space == "cosine":
                # The binding normalizes with a float32 scalar loop, so compare
                # against the same math with a tight tolerance rather than bits.
                expected = raw / (np.linalg.norm(raw, axis=1, keepdims=True) + 1e-30)
                np.testing.assert_allclose(got, expected[:50].astype(np.float32),
                                            rtol=1e-6, atol=1e-6, err_msg=f"space={space}")
            else:  # ip stores vectors verbatim
                self.assertTrue(np.array_equal(got, raw[:50]), f"space={space}")

    def test_update_delete_replace_save_load_and_pickle(self):
        dim, n = 16, 200
        rng = np.random.default_rng(7)
        data = rng.random((n, dim), dtype=np.float32)
        labels = np.arange(n, dtype=np.int64)

        p = make_index("l2", dim, n, allow_replace_deleted=True)
        p.add_items(data, labels)

        # Same label re-added updates the stored vector in place.
        updated = np.full(dim, 7.5, dtype=np.float32)
        p.add_items(updated[None, :], np.array([42], dtype=np.int64))
        self.assertTrue(np.array_equal(p.get_items([42])[0], updated))

        # Delete + replace through the deleted-element slot.
        p.mark_deleted(7)
        with self.assertRaises(RuntimeError):
            p.get_items([7])
        replacement = np.full(dim, -3.25, dtype=np.float32)
        p.add_items(replacement[None, :], np.array([7], dtype=np.int64),
                    replace_deleted=True)
        self.assertTrue(np.array_equal(p.get_items([7])[0], replacement))

        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "index.bin")
            p.save_index(path)

            p_loaded = hnswlib.Index(space="l2", dim=dim)
            p_loaded.load_index(path, max_elements=n * 2,
                                allow_replace_deleted=True)
            probe = labels[:64].reshape(8, 8)
            self.assertTrue(np.array_equal(p.get_items(probe),
                                           p_loaded.get_items(probe)))
            self.assertTrue(np.array_equal(p_loaded.get_items([42])[0], updated))
            self.assertTrue(np.array_equal(p_loaded.get_items([7])[0], replacement))

            # Pickle round trip exercises getIndexParams/setAnnData; the fast
            # fetch must keep working on the unpickled index.
            p_pickled = pickle.loads(pickle.dumps(p))
            self.assertTrue(np.array_equal(p_pickled.get_items(probe),
                                           p.get_items(probe)))


if __name__ == "__main__":
    unittest.main()
