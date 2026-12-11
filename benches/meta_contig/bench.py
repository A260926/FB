"""Time metagenomic-mode gene prediction on a single assembled contig.

Usage (after installing the package)::

    python benches/meta_contig/bench.py [path/to/contig.fna[.gz]] [-r RUNS]

Without a path, the bundled NCTC11397 genome from the test data is used.
"""

import argparse
import gzip
import os
import resource
import time

import pyrodigal
from pyrodigal.tests.fasta import parse

DEFAULT = os.path.join(
    os.path.dirname(pyrodigal.__file__),
    "tests",
    "data",
    "GCF_001457455.1_NCTC11397_genomic.fna.gz",
)

parser = argparse.ArgumentParser()
parser.add_argument("path", nargs="?", default=DEFAULT)
parser.add_argument("-r", "--runs", type=int, default=1)
args = parser.parse_args()

opener = gzip.open if args.path.endswith(".gz") else open
with opener(args.path, "rt") as f:
    records = list(parse(f))

finder = pyrodigal.GeneFinder(meta=True)
for run in range(args.runs):
    for record in records:
        t0 = time.process_time()
        genes = finder.find_genes(record.seq)
        elapsed = time.process_time() - t0
        print(
            "{}\tlength={}\tgenes={}\tbin={}\tcpu={:.3f}s".format(
                record.id,
                len(record.seq),
                len(genes),
                genes.metagenomic_bin.description if genes.metagenomic_bin else None,
                elapsed,
            )
        )

rss = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
print("peak_rss={}".format(rss))
