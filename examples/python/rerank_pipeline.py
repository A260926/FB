"""Two-stage retrieval: HNSW candidate generation followed by exact re-ranking.

Run from the repository root after building the extension in place:

    python3 setup.py build_ext --inplace
    PYTHONPATH=. python3 examples/python/rerank_pipeline.py
"""
import resource
import sys
import time

import numpy as np

import hnswlib


def peak_rss_mib():
    rss = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    # ru_maxrss is bytes on macOS and KiB on Linux
    return rss / (2 ** 20) if sys.platform == "darwin" else rss / 1024.0


def fetch_candidates(index, labels):
    vectors = index.get_items(labels)
    if vectors.shape[0] != labels.size:
        print(f"warning: get_items returned {vectors.shape[0]} rows for {labels.size} labels")
        vectors = index.get_items(labels.reshape(-1))
    return vectors


def main():
    dim, num_elements, num_queries, k = 96, 30000, 3000, 40
    rng = np.random.default_rng(7)
    data = rng.standard_normal((num_elements, dim), dtype=np.float32)
    queries = rng.standard_normal((num_queries, dim), dtype=np.float32)

    t0 = time.perf_counter()
    index = hnswlib.Index(space="l2", dim=dim)
    index.init_index(max_elements=num_elements, ef_construction=80, M=16)
    index.add_items(data)
    index.set_ef(2 * k)
    t_build = time.perf_counter() - t0

    t0 = time.perf_counter()
    labels, _ = index.knn_query(queries, k=k)
    t_query = time.perf_counter() - t0

    rss_before = peak_rss_mib()
    t0 = time.perf_counter()
    cpu0 = time.process_time()
    candidates = fetch_candidates(index, labels)
    cpu_fetch = time.process_time() - cpu0
    t_fetch = time.perf_counter() - t0
    rss_after = peak_rss_mib()

    t0 = time.perf_counter()
    cand = candidates.reshape(num_queries, k, dim)
    exact = ((cand - queries[:, None, :]) ** 2).sum(axis=2)
    order = np.argsort(exact, axis=1, kind="stable")
    reranked = np.take_along_axis(labels, order, axis=1)
    t_rerank = time.perf_counter() - t0

    print(f"index        {num_elements} x {dim}  build {t_build:.3f}s")
    print(f"knn_query    {num_queries} queries, k={k}  {t_query:.3f}s")
    print(f"get_items    {labels.size} rows  wall {t_fetch:.3f}s  cpu {cpu_fetch:.3f}s")
    print(f"result       {candidates.nbytes / 2 ** 20:.1f} MiB")
    print(f"peak rss     {rss_before:.1f} MiB -> {rss_after:.1f} MiB")
    print(f"rerank       {t_rerank:.3f}s  top1 changed for {(reranked[:, 0] != labels[:, 0]).sum()} queries")


if __name__ == "__main__":
    main()
