#!/usr/bin/env bash
# Trains a BPE model on a generated multilingual corpus and reports time / peak memory.
# usage: tools/bench_train.sh [lines] [vocab_size]
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LINES="${1:-12000}"; VOCAB="${2:-6000}"
B="$ROOT/build"
if [ ! -x "$B/src/spm_train" ]; then
  mkdir -p "$B"
  (cd "$B" && cmake .. -DSPM_ENABLE_SHARED=OFF -DSPM_ENABLE_TCMALLOC=OFF -DCMAKE_BUILD_TYPE=Release >/dev/null && make -j4 spm_train >/dev/null 2>&1)
fi
OUTD="$B/bench"; mkdir -p "$OUTD"
python3 "$ROOT/tools/make_corpus.py" "$OUTD/corpus.txt" --lines "$LINES" --seed 1
echo "corpus: $(wc -c < "$OUTD/corpus.txt") bytes, $LINES lines"
if [ "$(uname)" = Darwin ]; then TIMEFLAG=-l; else TIMEFLAG=-v; fi
/usr/bin/time $TIMEFLAG "$B/src/spm_train" --input="$OUTD/corpus.txt" --model_prefix="$OUTD/bpe" \
  --model_type=bpe --vocab_size="$VOCAB" --character_coverage=0.9995 --num_threads=1 --minloglevel=1 \
  2> "$OUTD/time.txt"
grep -E "real|user|maximum resident|Maximum resident|Elapsed" "$OUTD/time.txt"
echo "vocab: $(wc -l < "$OUTD/bpe.vocab") pieces, sha256 $(shasum -a 256 "$OUTD/bpe.vocab" | cut -c1-16)"
