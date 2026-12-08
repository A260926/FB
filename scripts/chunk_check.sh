#!/bin/sh
# Compares csvnorm output when stdin arrives in small pieces against the
# default run, then reports peak memory of the default run on bigger inputs.
set -u
cd "$(dirname "$0")/.."

cargo build -q --release --manifest-path tools/csvnorm/Cargo.toml || exit 1
TARGET="${CARGO_TARGET_DIR:-tools/csvnorm/target}"
BIN="$TARGET/release/csvnorm"
SAMPLE=data/tickets_sample.csv
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

"$BIN" < "$SAMPLE" > "$TMP/default.csv"
echo "default: $(wc -c < "$TMP/default.csv" | tr -d ' ') bytes out"

for seed in 1 2 3; do
  if "$BIN" --stream --chunks "$seed" < "$SAMPLE" > "$TMP/piece.csv" 2> "$TMP/err.txt"; then
    if cmp -s "$TMP/default.csv" "$TMP/piece.csv"; then
      echo "--stream --chunks $seed: same as default"
    else
      echo "--stream --chunks $seed: output differs from default"
    fi
  else
    echo "--stream --chunks $seed: failed: $(cat "$TMP/err.txt")"
  fi
done

peak_rss() {
  if [ "$(uname)" = Darwin ]; then
    /usr/bin/time -l "$BIN" < "$1" 2>&1 > /dev/null | awk '/maximum resident set size/ {printf "%.1f MiB", $1/1048576}'
  else
    /usr/bin/time -v "$BIN" < "$1" 2>&1 > /dev/null | awk -F: '/Maximum resident set size/ {printf "%.1f MiB", $2/1024}'
  fi
}

for copies in 16 128; do
  head -n 1 "$SAMPLE" > "$TMP/big.csv"
  i=0
  while [ $i -lt $copies ]; do tail -n +2 "$SAMPLE" >> "$TMP/big.csv"; i=$((i+1)); done
  echo "default, $(wc -c < "$TMP/big.csv" | tr -d ' ') bytes in: peak RSS $(peak_rss "$TMP/big.csv")"
done
