"""Regression tests for the batch overlap join served by NCLS64.all_overlaps_both.

The batch result must be exactly the union of the per-query results (every
overlapping interval reported, duplicates preserved), ordered by the caller's
query order, and must preserve the engine's established semantics for
zero-length queries, zero-length intervals, duplicate intervals and negative
coordinates.
"""
import numpy as np

from ncls import NCLS


def _normalize(s, e):
    # Mirror intervaldb.c: intervals/queries with a negative start are
    # reflected into positive orientation before the strict overlap test.
    return (-e, -s) if s < 0 else (s, e)


def _brute_force(starts, ends, ids, q_starts, q_ends, q_ids):
    pairs = []
    for q in range(len(q_starts)):
        qs, qe = _normalize(int(q_starts[q]), int(q_ends[q]))
        for j in range(len(starts)):
            is_, ie = _normalize(int(starts[j]), int(ends[j]))
            if is_ < qe and qs < ie:  # strict half-open overlap
                pairs.append((int(q_ids[q]), int(ids[j])))
    return sorted(pairs)


def _per_query(tree, q_starts, q_ends, q_ids):
    query_col, interval_col = [], []
    for q in range(len(q_starts)):
        for _s, _e, target_id in tree.find_overlap(int(q_starts[q]), int(q_ends[q])):
            query_col.append(int(q_ids[q]))
            interval_col.append(int(target_id))
    return np.asarray(query_col, dtype=np.int64), np.asarray(interval_col, dtype=np.int64)


def _assert_matches_reference(name, starts, ends, ids, q_starts, q_ends, q_ids):
    tree = NCLS(np.asarray(starts, dtype=np.int64),
                np.asarray(ends, dtype=np.int64),
                np.asarray(ids, dtype=np.int64))
    got_q, got_i = tree.all_overlaps_both(
        np.asarray(q_starts, dtype=np.int64),
        np.asarray(q_ends, dtype=np.int64),
        np.asarray(q_ids, dtype=np.int64),
    )
    got_q = np.asarray(got_q, dtype=np.int64)
    got_i = np.asarray(got_i, dtype=np.int64)

    # exact ordered parity with the per-query engine path
    ref_q, ref_i = _per_query(tree, q_starts, q_ends, q_ids)
    assert got_q.shape == ref_q.shape and got_i.shape == ref_i.shape, name
    assert np.array_equal(got_q, ref_q) and np.array_equal(got_i, ref_i), name

    # exact pair set against an independent brute-force oracle
    assert sorted(zip(got_q.tolist(), got_i.tolist())) == _brute_force(
        starts, ends, ids, q_starts, q_ends, q_ids), name
    return got_q, got_i


def test_crafted_edge_cases():
    starts = [10, 10, 15, 0, 20, -100, -60, -15, 100, 100]
    ends = [20, 20, 15, 10, 30, -50, -40, -15, 200, 200]
    ids = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9]
    q_starts = [15, 10, 20, 0, 25, -80, -55, -15, 150, 100, 200, -100, -50, 1000]
    q_ends = [15, 11, 21, 5, 25, -70, -45, -15, 160, 101, 201, -90, -40, 1001]
    q_ids = [100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113]
    got_q, got_i = _assert_matches_reference(
        "crafted", starts, ends, ids, q_starts, q_ends, q_ids)

    # A zero-length query strictly inside duplicate [10, 20] intervals must
    # still return every duplicate (the batch used to drop empty queries).
    assert sorted(got_i[got_q == 100].tolist()) == [0, 1]
    # The zero-length query at -15 reflects to point 15 and hits the same
    # duplicate [10, 20] intervals under the engine's orientation rule.
    assert sorted(got_i[got_q == 107].tolist()) == [0, 1]


def test_zero_length_semantics():
    # one zero-length index interval at point 15 (id 42)
    tree = NCLS(np.array([15], dtype=np.int64),
                np.array([15], dtype=np.int64),
                np.array([42], dtype=np.int64))
    qs = np.array([14, 15, 16, 12], dtype=np.int64)
    qe = np.array([16, 15, 17, 18], dtype=np.int64)
    qid = np.array([7, 8, 9, 10], dtype=np.int64)
    gq, gi = tree.all_overlaps_both(qs, qe, qid)
    # [14,16) and [12,18) strictly contain point 15 -> hits; [15,15] vs
    # [15,15] and [16,17) do not overlap the point under strict semantics.
    assert gq.tolist() == [7, 10]
    assert gi.tolist() == [42, 42]


def test_duplicate_intervals_all_reported():
    n = 50
    starts = np.full(n, 100, dtype=np.int64)
    ends = np.full(n, 200, dtype=np.int64)
    ids = np.arange(n, dtype=np.int64)
    tree = NCLS(starts, ends, ids)
    gq, gi = tree.all_overlaps_both(
        np.array([150], dtype=np.int64), np.array([151], dtype=np.int64),
        np.array([0], dtype=np.int64))
    assert gq.tolist() == [0] * n
    assert sorted(gi.tolist()) == list(range(n))


def test_randomized_parity_and_query_order():
    for seed, n, nq, genome, dense, sign in [
        (1, 800, 1200, 100_000, False, False),
        (2, 800, 1200, 100_000, False, True),
        (3, 1500, 2000, 3_000, True, False),
        (4, 1500, 2000, 3_000, True, True),
    ]:
        r = np.random.default_rng(seed)
        starts = r.integers(0, genome, n).astype(np.int64)
        lengths = r.integers(0 if dense else 1, 400 if dense else 1000, n).astype(np.int64)
        ends = starts + lengths
        ids = np.arange(n, dtype=np.int64)
        q_starts = r.integers(-genome // 4 if sign else 0, genome, nq).astype(np.int64)
        q_lengths = r.integers(0, 800 if dense else 3000, nq).astype(np.int64)
        q_ends = q_starts + q_lengths
        # arbitrary caller ids (including negatives), proving the first column
        # carries the caller's ids in the caller's query order.
        q_ids = r.integers(-10**6, 10**6, nq).astype(np.int64)
        _assert_matches_reference(
            f"random-{seed}", starts, ends, ids, q_starts, q_ends, q_ids)


def test_empty_inputs():
    tree = NCLS(np.array([1, 2], dtype=np.int64),
                np.array([3, 4], dtype=np.int64),
                np.array([0, 1], dtype=np.int64))
    gq, gi = tree.all_overlaps_both(np.empty(0, dtype=np.int64),
                                    np.empty(0, dtype=np.int64),
                                    np.empty(0, dtype=np.int64))
    assert len(gq) == 0 and len(gi) == 0
    assert np.asarray(gq).dtype == np.int64 and np.asarray(gi).dtype == np.int64

    empty_tree = NCLS(np.empty(0, dtype=np.int64),
                      np.empty(0, dtype=np.int64),
                      np.empty(0, dtype=np.int64))
    assert empty_tree.all_overlaps_both(
        np.array([1], dtype=np.int64), np.array([2], dtype=np.int64),
        np.array([0], dtype=np.int64)) == ([], [])


def test_results_follow_caller_query_order_with_shuffled_ids():
    starts = np.array([0, 10, 20, 30], dtype=np.int64)
    ends = np.array([100, 100, 100, 100], dtype=np.int64)
    ids = np.array([0, 1, 2, 3], dtype=np.int64)
    tree = NCLS(starts, ends, ids)
    # queries deliberately out of coordinate order; caller ids are shuffled.
    q_starts = np.array([30, 0, 20, 10], dtype=np.int64)
    q_ends = np.array([31, 1, 21, 11], dtype=np.int64)
    q_ids = np.array([900, 800, 700, 600], dtype=np.int64)
    gq, gi = tree.all_overlaps_both(q_starts, q_ends, q_ids)
    ref_q, ref_i = _per_query(tree, q_starts, q_ends, q_ids)
    assert np.array_equal(gq, ref_q)
    assert np.array_equal(gi, ref_i)
    # groups appear in the caller's query-id order.
    positions = {int(qid): np.flatnonzero(gq == qid) for qid in q_ids}
    for a, b in zip(q_ids[:-1], q_ids[1:]):
        pa, pb = positions[int(a)], positions[int(b)]
        assert len(pa) and len(pb) and pa[-1] < pb[0]
