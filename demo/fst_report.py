"""Genome-wide Fst report on simulated cohorts.

Build the extensions first (from the repository root):
    SETUPTOOLS_SCM_PRETEND_VERSION=1.3.13 python setup.py build_ext --inplace -j 2
then run:
    python demo/fst_report.py
"""
import os
import sys
import time
import tracemalloc
import warnings

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import allel  # noqa: E402

warnings.simplefilter('ignore')


def simulate(rng, n_variants, sizes, drift=0.15):
    p0 = rng.beta(0.6, 0.6, size=n_variants)
    cols = []
    for k, n in enumerate(sizes):
        pk = np.clip(p0 + rng.normal(0, drift, n_variants), 0, 1) if k else p0
        cols.append(np.repeat(pk[:, None], n, 1))
    freq = np.concatenate(cols, 1)
    g = (rng.random((n_variants, freq.shape[1], 2)) < freq[:, :, None]).astype('i1')
    g[rng.random(g.shape[:2]) < 0.03] = -1
    return g


def subpops_for(sizes):
    edges = np.cumsum([0] + list(sizes))
    return [list(range(edges[i], edges[i + 1])) for i in range(len(sizes))]


def low_coverage(rng, g, start, stop, rate=0.96):
    block = g[start:stop]
    block[rng.random(block.shape[:2]) < rate] = -1
    g[start:stop] = block


def report(label, g, subpops, blen=1000):
    fst, se, vb, vj = allel.average_weir_cockerham_fst(g, subpops, blen=blen)
    whole = allel.moving_weir_cockerham_fst(g, subpops, size=len(g))
    print('%-34s fst=%.6f se=%.6f blocks=%d | one window over all variants: %.6f'
          % (label, fst, se, len(vb), whole[0]))


def footprint(label, g, subpops):
    tracemalloc.start()
    t0 = time.process_time()
    fst = allel.average_weir_cockerham_fst(g, subpops, blen=1000)[0]
    cpu = time.process_time() - t0
    peak = tracemalloc.get_traced_memory()[1]
    tracemalloc.stop()
    print('%-34s fst=%.6f traced peak=%.1f MiB cpu=%.2f s (input %.1f MiB)'
          % (label, fst, peak / 2**20, cpu, g.nbytes / 2**20))


def main():
    rng = np.random.default_rng(42)
    sizes2 = [80, 80]
    sp2 = subpops_for(sizes2)
    g = simulate(rng, 20000, sizes2)
    report('two cohorts', g, sp2)
    low_coverage(rng, g, 6000, 6800)
    report('two cohorts + low-coverage stretch', g, sp2)

    sizes3 = [30, 50, 40]
    g3 = simulate(rng, 8000, sizes3)
    report('three cohorts', g3, subpops_for(sizes3))
    low_coverage(rng, g3, 2000, 2400, rate=0.97)
    report('three cohorts + low-coverage stretch', g3, subpops_for(sizes3))

    g = simulate(rng, 30000, [100, 100])
    sp = subpops_for([100, 100])
    footprint('biallelic panel', g, sp)
    site = 12345
    g[site] = np.where(rng.random(g.shape[1:]) < 0.5, rng.integers(0, 40, size=g.shape[1:]), g[site])
    footprint('same panel, one 40-allele site', g, sp)


if __name__ == '__main__':
    main()
