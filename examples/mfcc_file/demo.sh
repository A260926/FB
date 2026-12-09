#!/usr/bin/env bash
# Builds mfcc_file, renders the same recording as 16-bit stereo and 8-bit
# mono/stereo WAVE files and extracts MFCC features from each of them.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
build="${BUILD_DIR:-$root/build}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release -DAquila_BUILD_TESTS=OFF >/dev/null
cmake --build "$build" --target mfcc_file -j 4 >/dev/null
tool="$build/examples/mfcc_file/mfcc_file"

python3 "$here/make_wav.py" "$work/s16.wav" 22050 16 2 20 7
python3 "$here/make_wav.py" "$work/m8.wav"  22050 8  1 20 7
python3 "$here/make_wav.py" "$work/s8.wav"  22050 8  2 20 7

for f in s16 m8 s8; do
    start=$(python3 -c 'import time; print(time.time())')
    "$tool" 1024 256 13 "$work/$f.wav" > "$work/$f.txt"
    end=$(python3 -c 'import time; print(time.time())')
    printf '%-4s %6d frames  %.2f s\n' "$f" "$(grep -vc '^#' "$work/$f.txt")" \
        "$(python3 -c "print($end - $start)")"
done

python3 - "$work" <<'PY'
import sys, statistics
work = sys.argv[1]
def load(name):
    rows = {}
    for line in open(f"{work}/{name}.txt"):
        if line.startswith('#'):
            continue
        p = line.split()
        rows[(int(p[1]), int(p[2]))] = [float(v) for v in p[3:]]
    return rows
ref = load('s16')
for name in ('m8', 's8'):
    other = load(name)
    ratios = [ref[k][0] / other[k][0] for k in other if k in ref and other[k][0]]
    print(f"{name}: c0(16-bit)/c0({name}) median={statistics.median(ratios):.1f} "
          f"min={min(ratios):.1f} max={max(ratios):.1f} (same recording, expected ~258)")
PY
