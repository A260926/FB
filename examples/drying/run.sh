#!/bin/bash
# Runs the two wall-drying decks (same wall, metre vs millimetre input units)
# and prints the core humidity at the last step plus the number of
# Newton iterations reported by the solver.
# usage: examples/drying/run.sh <path-to-oofem-executable>
# This trimmed tree ships only the core and transport (tm) modules; configure with
#   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF \
#         -DUSE_SM=OFF -DUSE_FM=OFF -DUSE_MPM=OFF -DUSE_SHARED_LIB=OFF
set -u
exe=${1:?usage: run.sh <oofem executable>}
case "$exe" in /*) ;; *) exe="$(pwd)/$exe" ;; esac
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
for deck in wall_m_day wall_mm_day; do
    cp "$here/$deck.in" "$work/"
    ( cd "$work" && "$exe" -f "$deck.in" > "$deck.log" 2>&1 )
    rc=$?
    iters=$(grep -cE '^NRSolver: +[0-9]+' "$work/$deck.log")
    core=$(awk '/DofManager output/{f=1} f && /dof 14/{print $4; exit}' "$work/$deck.out" 2>/dev/null)
    echo "$deck exit=$rc newton_iterations=$iters core_humidity=${core:-n/a}"
done
rm -rf "$work"
