# Copyright (c) 2023 ING Analytics Wholesale Banking
"""Online name-matching load test: small request batches against a large tf-idf registry.

The registry (company names -> char 3-gram tf-idf, l2 normalised) is built once and kept
as float32 CSR to save memory; incoming requests are vectorised with the same vocabulary
(float64, like most vectorisers produce) and matched with ``sp_matmul_topn``.

    python bench/registry_match.py                 # defaults: 300k registry, 200 requests
    python bench/registry_match.py --registry 100000 --requests 50

Build the extension first (``tools/build_inplace.sh``) or install the package.
"""

from __future__ import annotations

import argparse
import gc
import multiprocessing as mp
import pickle
import resource
import sys
import tempfile
import time
from pathlib import Path

import numpy as np
from scipy import sparse

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))

from sparse_dot_topn import sp_matmul_topn  # noqa: E402

WORDS = ["NORTH", "SOUTH", "BLUE", "RIVER", "STONE", "OAK", "PINE", "SUMMIT", "HARBOR", "EAGLE", "LAKE",
         "GOLD", "SILVER", "RED", "BRIDGE", "VALLEY", "PEAK", "FIELD", "CREST", "BAY", "STAR", "LIGHT"]
KINDS = ["CAPITAL", "HOLDINGS", "TRUST", "PARTNERS", "ENERGY", "MEDICAL", "REALTY", "FUND", "LOGISTICS",
         "FOODS", "MOTORS", "LABS", "MEDIA", "MINING", "SOFTWARE", "INSURANCE", "BANCORP"]
LEGAL = ["INC", "LLC", "LTD", "CORP", "CO", "LP", "PLC", "GMBH", "AG", "SA"]
LETTERS = np.array(list("ABCDEFGHIJKLMNOPRSTUVWY"))


def rand_names(rng: np.random.Generator, n: int) -> list[str]:
    out = []
    for _ in range(n):
        stem = "".join(rng.choice(LETTERS, rng.integers(4, 9)))
        parts = [stem]
        if rng.random() < 0.5:
            parts.append(WORDS[rng.integers(len(WORDS))])
        if rng.random() < 0.7:
            parts.append(KINDS[rng.integers(len(KINDS))])
        parts.append(LEGAL[rng.integers(len(LEGAL))])
        out.append(" ".join(parts))
    return out


def tfidf(names: list[str], vocab: dict | None = None, idf: np.ndarray | None = None):
    grow = vocab is None
    vocab = {} if vocab is None else vocab
    rows, cols, vals = [], [], []
    for r, s in enumerate(names):
        s = f" {s} "
        counts: dict[int, int] = {}
        for i in range(len(s) - 2):
            j = vocab.get(s[i : i + 3])
            if j is None:
                if not grow:
                    continue
                j = vocab[s[i : i + 3]] = len(vocab)
            counts[j] = counts.get(j, 0) + 1
        for j, c in counts.items():
            rows.append(r)
            cols.append(j)
            vals.append(c)
    m = sparse.csr_matrix((np.asarray(vals, float), (rows, cols)), shape=(len(names), len(vocab)))
    if idf is None:
        df = np.bincount(m.indices, minlength=m.shape[1])
        idf = np.log((1 + m.shape[0]) / (1 + df)) + 1.0
    m = sparse.csr_matrix(m @ sparse.diags(idf))
    norm = np.sqrt(np.asarray(m.multiply(m).sum(axis=1)).ravel())
    norm[norm == 0] = 1.0
    m = sparse.csr_matrix(sparse.diags(1.0 / norm) @ m)
    m.sort_indices()
    return m, vocab, idf


def maxrss_mib() -> float:
    r = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    return r / 2**20 if sys.platform == "darwin" else r / 2**10


def build_registry(n: int, seed: int, out: str) -> None:
    """Runs in a child process so that the registry build does not pollute the RSS high-water mark."""
    rng = np.random.default_rng(seed)
    names = rand_names(rng, n)
    reg, vocab, idf = tfidf(names)
    reg = reg.astype(np.float32)  # registry kept in single precision
    with open(out, "wb") as fh:
        pickle.dump((names, reg, vocab, idf), fh, protocol=pickle.HIGHEST_PROTOCOL)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--registry", type=int, default=300_000)
    ap.add_argument("--requests", type=int, default=200)
    ap.add_argument("--seed", type=int, default=2023)
    args = ap.parse_args()

    with tempfile.TemporaryDirectory() as tmp:
        path = f"{tmp}/registry.pkl"
        child = mp.get_context("spawn").Process(target=build_registry, args=(args.registry, args.seed, path))
        child.start()
        child.join()
        with open(path, "rb") as fh:
            names, reg, vocab, idf = pickle.load(fh)
    rng = np.random.default_rng(args.seed + 1)
    gc.collect()
    print(f"registry: {reg.shape[0]} names, {reg.shape[1]} trigrams, nnz={reg.nnz}")
    base = maxrss_mib()

    lat = []
    for _ in range(args.requests):
        k = int(rng.integers(1, 9))
        picks = [names[i] for i in rng.integers(0, len(names), k)]
        req, _, _ = tfidf(picks, vocab, idf)
        t0 = time.perf_counter()
        sp_matmul_topn(req, reg.T, top_n=5, threshold=0.6, sort=True)
        lat.append(time.perf_counter() - t0)
    lat_ms = np.asarray(lat) * 1e3
    print(f"requests of 1-8 names: p50 {np.median(lat_ms):.1f} ms, p90 {np.percentile(lat_ms, 90):.1f} ms")

    batch, _, _ = tfidf([names[i] for i in rng.integers(0, len(names), 256)], vocab, idf)
    t0 = time.perf_counter()
    sp_matmul_topn(batch, reg, top_n=10, sort=True)
    print(f"nightly batch of 256 names: {1e3 * (time.perf_counter() - t0):.1f} ms")
    print(f"peak RSS growth after the registry was loaded: {maxrss_mib() - base:.1f} MiB")


if __name__ == "__main__":
    main()
