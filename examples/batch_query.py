"""Compare the batch query API against a plain per-vector loop.

    python examples/batch_query.py [n_queries]
"""
import sys
import time

import numpy as np

from annoy import AnnoyIndex

f, n_items, n_trees, k = 32, 50000, 8, 10
n_queries = int(sys.argv[1]) if len(sys.argv) > 1 else 20000

rng = np.random.default_rng(0)
data = rng.standard_normal((n_items, f)).astype(np.float32)
index = AnnoyIndex(f, "angular")
for i, v in enumerate(data):
    index.add_item(i, v)
index.set_seed(1)
index.build(n_trees)

queries = rng.standard_normal((n_queries, f)).astype(np.float32)

t0 = time.process_time()
loop = [index.get_nns_by_vector(q, k, include_distances=True) for q in queries]
t1 = time.process_time()
ids, dists = index.get_nns_by_vectors(queries, k, include_distances=True)
t2 = time.process_time()

same = all(ids[r].tolist() == loop[r][0] for r in range(n_queries))
print("queries=%d  loop %.1f us/query  batch %.1f us/query  speedup %.2fx  identical=%s"
      % (n_queries, (t1 - t0) / n_queries * 1e6, (t2 - t1) / n_queries * 1e6,
         (t1 - t0) / max(t2 - t1, 1e-9), same))
