#!/usr/bin/env python3
"""Differential testing for cbordump's CBOR pretty-print modes (-c/-f/-n),
which also exercise the rewritten input reader."""
import concurrent.futures as cf
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import diff_corpus as dc

PRETTY_FLAGS = [
    ('c', ['-c']),
    ('cf', ['-c', '-f']),
    ('cn', ['-c', '-n']),
    ('cfn', ['-c', '-f', '-n']),
]

jobs = []
for group, corpus in (('valid', dc.valid_corpus()), ('bad', dc.bad_corpus())):
    for name, data in corpus.items():
        p = os.path.join(dc.WORK, f'{group}__{name}.cbor')
        if not os.path.exists(p):
            with open(p, 'wb') as f:
                f.write(data)
        for mode in ('file', 'pipe'):
            for flabel, flags in PRETTY_FLAGS:
                jobs.append((group, name, mode, flabel, p, data, flags))

print(f"{len(jobs)} pretty-mode paired comparisons")
failures = []


def work(j):
    group, name, mode, flabel, p, data, flags = j
    rref = dc.run_one(dc.REF, p, mode, flags, data)
    rnew = dc.run_one(dc.NEW, p, mode, flags, data)
    return j, rref, rnew


with cf.ThreadPoolExecutor(max_workers=8) as ex:
    for i, (j, rref, rnew) in enumerate(ex.map(work, jobs)):
        if rref != rnew:
            failures.append((j, rref, rnew))
            if len(failures) <= 10:
                group, name, mode, flabel, p, data, flags = j
                print(f"DIFF {group}/{name} {mode} {flabel}")
                print(f"  ref rc={rref[0]} out={rref[1][:160]!r} err={rref[2][:160]!r}")
                print(f"  new rc={rnew[0]} out={rnew[1][:160]!r} err={rnew[2][:160]!r}")
        if (i + 1) % 4000 == 0:
            print(f"progress {i+1}/{len(jobs)} failures={len(failures)}")

print("pretty failures:", len(failures))
with open(os.path.join(dc.REPO, 'build', 'perf', 'pretty-failures.txt'), 'w') as f:
    for j, rr, rn in failures:
        f.write(repr((j, rr, rn)) + '\n')
sys.exit(1 if failures else 0)
