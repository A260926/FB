#!/bin/sh
# Unpack every archive in examples/ with zckcat and report exit status, CPU
# seconds, peak heap held (via heapwatch.dylib, if given) and the first
# diagnostic line.
abspath() { (cd "$(dirname "$1")" && printf '%s/%s\n' "$(pwd)" "$(basename "$1")"); }
ZCKCAT=$(abspath "${1:-build/zckcat}")
HEAPWATCH=${2:-}
[ -n "$HEAPWATCH" ] && HEAPWATCH=$(abspath "$HEAPWATCH")
DIR=$(cd "$(dirname "$0")" && pwd)
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
for f in "$DIR"/*.zck "$DIR"/damaged/*.zck; do
    : > "$OUT/heap"
    if [ -n "$HEAPWATCH" ]; then
        /usr/bin/time -p env HEAPWATCH_OUT="$OUT/heap" DYLD_INSERT_LIBRARIES="$HEAPWATCH" \
            "$ZCKCAT" "$f" > "$OUT/out" 2> "$OUT/err"
    else
        /usr/bin/time -p "$ZCKCAT" "$f" > "$OUT/out" 2> "$OUT/err"
    fi
    rc=$?
    cpu=$(awk '/^user/{u=$2} /^sys/{s=$2} END{printf "%.2f", u+s}' "$OUT/err")
    heap=$(sed -n 's/^peak_heap=\([0-9]*\).*/\1/p' "$OUT/heap" | awk '{printf "%.1f MiB", $1/1048576}')
    msg=$(grep -v -E '^(real|user|sys) ' "$OUT/err" | head -n 1)
    printf '%-36s exit=%-3s cpu=%ss heap=%-10s out=%-8s %s\n' "${f#$DIR/}" "$rc" "$cpu" \
        "${heap:--}" "$(wc -c < "$OUT/out" | tr -d ' ')" "${msg:-(no message)}"
done
( cd "$DIR" && "$ZCKCAT" primary.xml.zck | shasum -a 256 | awk '{print $1"  primary.xml"}' | cmp -s - primary.xml.sha256 ) \
    && echo "primary.xml.zck: content matches primary.xml.sha256" \
    || echo "primary.xml.zck: content MISMATCH"
