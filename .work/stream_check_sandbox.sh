#!/bin/sh
# Sandbox-friendly variant of scripts/stream_check.sh (fixed temp path).
set -e
file=${1:-data/stream_sample.xml}
bin=target/release/examples/stream
tmp=.work/streamcheck_tmp
mkdir -p "$tmp"

"$bin" "$file" --whole 2>/dev/null > "$tmp/whole.txt"
for mode in "--chunk 1" "--chunk 3" "--random 1" "--random 2" "--random 3" "--chunk 8192"; do
    "$bin" "$file" $mode 2>/dev/null > "$tmp/split.txt"
    if cmp "$tmp/whole.txt" "$tmp/split.txt" >/dev/null 2>&1; then
        echo "$mode: same events as --whole"
    else
        n=$(diff "$tmp/whole.txt" "$tmp/split.txt" | grep -c '^>' || true)
        echo "$mode: $n event lines differ from --whole"
    fi
done
echo "throughput (8192-byte pieces):"
"$bin" "$file" --chunk 8192
