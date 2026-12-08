#!/bin/sh
# Compare baseline and new parser throughput on the three workload classes.
# Usage: bench_cmp.sh <base_bin> <new_bin> [reps]
base=$1
new=$2
reps=${3:-5}
docs="big_bench_b64 big_bench_chat big_bench_attrs"
printf '%-16s %10s %10s %8s\n' doc base_MBps new_MBps ratio
for d in $docs; do
    bb=0
    nb=0
    i=0
    while [ $i -lt $reps ]; do
        b=$("$base" .work/$d.xml --chunk 8192 --quiet 2>&1 >/dev/null | awk '{print $7}')
        n=$("$new" .work/$d.xml --chunk 8192 --quiet 2>&1 >/dev/null | awk '{print $7}')
        bb=$(echo "$b $bb" | awk '{print ($1>$2)?$1:$2}')
        nb=$(echo "$n $nb" | awk '{print ($1>$2)?$1:$2}')
        i=$((i+1))
    done
    printf '%-16s %10s %10s %8s\n' "$d" "$bb" "$nb" "$(echo "$bb $nb" | awk '{printf "%.2fx", $1/$2}')"
done
