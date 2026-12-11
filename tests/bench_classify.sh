#!/bin/bash
# Single-thread classify throughput check on the fixture database.
#
#   tests/bench_classify.sh INSTALL_DIR [WORK_DIR] [PAIRS]
#
# Builds the data/ fixture database with INSTALL_DIR/kraken2-build (once per
# WORK_DIR), simulates PAIRS (default 40000) 150 bp read pairs with
# data/simulator.pl, then runs classify on one thread with a report and a
# Kraken output file, the way a profiling job on one core would.  Prints the
# run's own statistics plus the resource summary from /usr/bin/time.

set -euo pipefail
INST=$(cd "${1:?usage: $0 INSTALL_DIR [WORK_DIR] [PAIRS]}" && pwd)
REPO=$(cd "$(dirname "$0")/.." && pwd)
WORK=${2:-$(mktemp -d "${TMPDIR:-/tmp}/k2bench.XXXXXX")}
PAIRS=${3:-40000}
mkdir -p "$WORK"
cd "$WORK"
echo "work dir: $WORK"

if [ ! -s db/hash.k2d ]; then
  rm -rf db
  mkdir -p db/taxonomy
  cp "$REPO/data/nodes.dmp" "$REPO/data/names.dmp" db/taxonomy/
  cat "$REPO"/data/*.fa > lib.fa
  "$INST/kraken2-build" --db db --add-to-library lib.fa > build.log 2>&1
  "$INST/kraken2-build" --db db --build --threads 1 --subblock-size 8192 >> build.log 2>&1
fi

if [ ! -s "reads_${PAIRS}_1.fq" ]; then
  PERL_HASH_SEED=0 PERL_PERTURB_KEYS=0 perl "$REPO/data/simulator.pl" \
    --random-seed 42 --num-frags "$PAIRS" --read-length 150 \
    --frag-dist-params 360,45 --error_rate 0.01 \
    --output-format "reads_${PAIRS}#.fq" "$REPO"/data/*.fa
fi

TIME=(/usr/bin/time)
if [ "$(uname)" = Darwin ]; then TIME+=(-l); else TIME+=(-v); fi

"${TIME[@]}" "$INST/classify" -H db/hash.k2d -t db/taxo.k2d -o db/opts.k2d \
  -p 1 -P -R report.txt -O kraken.out \
  "reads_${PAIRS}_1.fq" "reads_${PAIRS}_2.fq"
