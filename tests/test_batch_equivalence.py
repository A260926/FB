import numpy as np

from ncls import NCLS


def per_query_pairs(tree, query_starts, query_ends, query_ids):
    left, right = [], []
    for q in range(len(query_starts)):
        for (_, _, target_id) in tree.find_overlap(int(query_starts[q]), int(query_ends[q])):
            left.append(query_ids[q])
            right.append(target_id)
    return np.asarray(left, dtype=np.int64), np.asarray(right, dtype=np.int64)


def assert_batch_matches_per_query(starts, ends, ids, query_starts, query_ends, query_ids):
    tree = NCLS(np.asarray(starts), np.asarray(ends), np.asarray(ids))
    left, right = tree.all_overlaps_both(
        np.asarray(query_starts), np.asarray(query_ends), np.asarray(query_ids)
    )
    expected_left, expected_right = per_query_pairs(
        tree, np.asarray(query_starts), np.asarray(query_ends), np.asarray(query_ids)
    )
    np.testing.assert_array_equal(np.asarray(left), expected_left)
    np.testing.assert_array_equal(np.asarray(right), expected_right)


def test_batch_matches_per_query_with_zero_length_queries():
    # The batch API used to drop zero-length queries while find_overlap()
    # still reported hits for them.
    starts = np.array([10, 20, 20], dtype=np.int64)
    ends = np.array([15, 25, 30], dtype=np.int64)
    ids = np.array([0, 1, 2], dtype=np.int64)
    query_starts = np.array([0, 10, 10, 5, 19], dtype=np.int64)
    query_ends = np.array([16, 10, 12, 5, 20], dtype=np.int64)
    query_ids = np.array([100, 101, 102, 103, 104], dtype=np.int64)
    assert_batch_matches_per_query(starts, ends, ids, query_starts, query_ends, query_ids)


def test_batch_matches_per_query_for_zero_length_intervals():
    starts = np.array([5, 5, 8, 20], dtype=np.int64)
    ends = starts.copy()
    ids = np.arange(4, dtype=np.int64)
    query_starts = np.array([0, 5, 6, 19, 20], dtype=np.int64)
    query_ends = np.array([10, 5, 7, 21, 20], dtype=np.int64)
    query_ids = np.arange(100, 105, dtype=np.int64)
    assert_batch_matches_per_query(starts, ends, ids, query_starts, query_ends, query_ids)


def test_batch_matches_per_query_with_negative_coordinates():
    starts = np.array([-20, -10, -5, 0, 5, 10], dtype=np.int64)
    ends = np.array([-15, -1, 0, 5, 10, 20], dtype=np.int64)
    ids = np.arange(6, dtype=np.int64)
    query_starts = np.array([-20, -12, -5, 0, 5, 10, -1], dtype=np.int64)
    query_ends = np.array([-15, -6, 0, 5, 10, 20, 0], dtype=np.int64)
    query_ids = np.arange(100, 107, dtype=np.int64)
    assert_batch_matches_per_query(starts, ends, ids, query_starts, query_ends, query_ids)


def test_batch_preserves_query_order_and_duplicates():
    starts = np.array([0, 0, 3, 10], dtype=np.int64)
    ends = np.array([5, 5, 20, 30], dtype=np.int64)
    ids = np.array([7, 7, 8, 9], dtype=np.int64)
    query_starts = np.array([4, 0, 4, 0], dtype=np.int64)
    query_ends = np.array([11, 6, 11, 6], dtype=np.int64)
    query_ids = np.array([42, 41, 42, 41], dtype=np.int64)
    assert_batch_matches_per_query(starts, ends, ids, query_starts, query_ends, query_ids)


def test_batch_matches_per_query_with_many_hits_per_query():
    starts = np.array([0], dtype=np.int64)
    ends = np.array([5000], dtype=np.int64)
    ids = np.array([0], dtype=np.int64)
    query_starts = np.arange(0, 6000, 2, dtype=np.int64)
    query_ends = query_starts + 1
    query_ids = np.arange(len(query_starts), dtype=np.int64)
    assert_batch_matches_per_query(starts, ends, ids, query_starts, query_ends, query_ids)
