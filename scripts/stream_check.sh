#!/bin/sh
# Feeds a document in socket-sized and random pieces and compares the
# events with feeding it in one piece.
#
# usage: scripts/stream_check.sh [file]
set -e
cd "$(dirname "$0")/.."
file=${1:-data/stream_sample.xml}
cargo build --release --quiet --example stream
bin=target/release/examples/stream
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

"$bin" "$file" --whole > "$tmp/whole.txt" 2>/dev/null
for mode in "--chunk 1" "--chunk 3" "--random 1" "--random 2" "--random 3" "--chunk 8192"; do
    # shellcheck disable=SC2086
    "$bin" "$file" $mode > "$tmp/split.txt" 2>/dev/null
    if cmp -s "$tmp/whole.txt" "$tmp/split.txt"; then
        echo "$mode: same events as --whole"
    else
        n=$(diff "$tmp/whole.txt" "$tmp/split.txt" | grep -c '^>' || true)
        echo "$mode: $n event lines differ from --whole"
    fi
done
echo "throughput (8192-byte pieces):"
"$bin" "$file" --chunk 8192 --quiet
