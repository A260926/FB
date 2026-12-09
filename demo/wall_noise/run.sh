#!/usr/bin/env bash
# Build a serial Ludwig (MPI stub) and run the wall-bounded fluctuating
# Cahn-Hilliard example. Prints the time-averaged <phi^2> in each lattice
# plane normal to the walls, plus the CPU time of the run.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)

if [ ! -x "$root/src/Ludwig.exe" ]; then
  [ -f "$root/config.mk" ] || sed 's/^CFLAGS .*/CFLAGS  = -O2 -DNDEBUG/' \
      "$root/config/unix-gcc-default.mk" > "$root/config.mk"
  make -C "$root" serial >/dev/null
  make -C "$root/target" >/dev/null
  make -C "$root/src" -j4 >/dev/null
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cp "$here/input" "$work/input"
cd "$work"
/usr/bin/time -p "$root/src/Ludwig.exe" > ludwig.log 2> time.txt
grep -E '^\[phi\]' ludwig.log | sed 's/^/stats /'
grep -E '^user' time.txt | sed 's/^/cpu /'

# plane-averaged <phi^2>, skipping the first 2000 steps
nz=32
for f in phi-0*.001-001; do
  t=${f#phi-}; t=${t%%.*}; t=$((10#$t))
  [ "$t" -ge 2000 ] || continue
  cat "$f"
done | awk -v nz=$nz '{ z = (NR-1) % nz; s[z] += $1*$1; n[z]++ }
  END { for (z = 0; z < nz; z++) printf "plane %2d  <phi^2> = %.4e\n", z+1, s[z]/n[z] }'
