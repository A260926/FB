#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# Offline regression for the normal-aware LDR candidate selection mode.
#
# Covers:
#   * deterministic normal texture generation (unit-circle edge, outside-circle
#     encodings, ranking-flip clusters, edge-block coverage);
#   * baseline -normal encoding and the new -normal-ldr-metric encoding, both
#     decoded through the unchanged decoder;
#   * independent angle/Lambert error reporting, cross-checked against the
#     codec's own metric implementation;
#   * bit-for-bit identical output on repeated encoding;
#   * an ordinary color texture encoded without -normal, proving the default
#     color and normal paths are unchanged.
set -euo pipefail
cd "$(dirname "$0")/.."

out=$(mktemp -d "${TMPDIR:-/tmp}/task-normal-ldr.XXXXXXXX")
trap 'rm -rf "$out"' EXIT

cmake -S . -B "$out/build" -DCMAKE_BUILD_TYPE=Release \
      -DASTCENC_UNIVERSAL_BUILD=OFF -DASTCENC_ISA_NONE=ON \
      -DASTCENC_ISA_NEON=OFF -DASTCENC_UNITTEST=OFF >/dev/null
cmake --build "$out/build" --parallel 3 >/dev/null

astcenc="$out/build/Source/astcenc-none"
checker="$out/build/Source/normal-ldr-check-none"

python3 -I task_support/make_normal_texture.py "$out/normal.tga"

# Small plain color texture, exercising the unchanged non-normal color path
printf '\000\000\002\000\000\000\000\000\000\000\000\000\004\000\004\000\030\040' >"$out/color.tga"
for i in 1 2 3 4 5 6 7 8; do
    printf '\200\177\377\321\231\331' >>"$out/color.tga"
done

run_encode() {
    local mode="$1"
    local quality="$2"
    local suffix="$3"
    "$astcenc" -cl "$out/normal.tga" "$out/n_${suffix}.astc" 4x4 "$quality" $mode -j 1 -silent
    "$astcenc" -dl "$out/n_${suffix}.astc" "$out/n_${suffix}.tga" -j 1 -silent
}

# Both normal modes, at a fast and a thorough preset
run_encode "-normal"            -fastest     "normal_fast"
run_encode "-normal-ldr-metric" -fastest     "metric_fast"
run_encode "-normal"            -medium      "normal_med"
run_encode "-normal-ldr-metric" -medium      "metric_med"

# Repeated encoding must be byte-identical (deterministic selection)
"$astcenc" -cl "$out/normal.tga" "$out/n_metric_rep.astc" 4x4 -medium \
           -normal-ldr-metric -j 1 -silent
cmp "$out/n_metric_med.astc" "$out/n_metric_rep.astc"

# Default color mode still works and produces one 16-byte block
"$astcenc" -cl "$out/color.tga" "$out/color.astc" 4x4 -fastest -j 1 -silent
"$astcenc" -dl "$out/color.astc" "$out/color_out.tga" -j 1 -silent
test "$(wc -c <"$out/color.astc")" -eq 32
test -s "$out/color_out.tga"

# The LDR_SRGB profile shares the metric (it stays an LDR unorm decode); the standalone checker is
# deliberately LDR-linear, so here we only prove the sRGB encode and standard decode succeed.
"$astcenc" -cs "$out/normal.tga" "$out/srgb.astc" 4x4 -medium -normal-ldr-metric -j 1 -silent
"$astcenc" -ds "$out/srgb.astc" "$out/srgb_out.tga" -j 1 -silent
test -s "$out/srgb_out.tga"

# Independent decode-path error reporting for every normal encoding
for suffix in normal_fast metric_fast normal_med metric_med; do
    "$checker" "$out/normal.tga" "$out/n_${suffix}.astc" | tee "$out/check_${suffix}.txt"
done

# The checker must have validated its local metric against the codec metric
grep -q "total codec metric:" "$out/check_metric_med.txt"

# The normal-aware mode must never score worse than the default normal mode on its own cost.
# Extract the "total codec metric" values and compare per preset.
metric_of() { sed -n 's/^  total codec metric: *//p' "$out/check_$1.txt"; }
for preset in fast med; do
    base=$(metric_of "normal_${preset}")
    metric=$(metric_of "metric_${preset}")
    python3 -I - "$base" "$metric" "$preset" <<'EOF'
import sys
base, metric, preset = float(sys.argv[1]), float(sys.argv[2]), sys.argv[3]
assert metric <= base + 1e-6, f"{preset}: metric mode cost {metric} exceeds normal mode {base}"
print(f"cost_{preset}: normal={base:.7f} normal_ldr_metric={metric:.7f}")
EOF
done

# At least one preset must select a different physical block via the new metric; otherwise the
# feature would be untested. The medium preset contains the ranking-flip clusters.
if cmp -s "$out/n_normal_med.astc" "$out/n_metric_med.astc"; then
    echo "ERROR: normal-aware metric never changed a block selection" >&2
    exit 1
fi
echo "selection_flip: medium preset keeps different candidates under the normal-aware metric"

# Both modes must decode cleanly and produce an image with the source dimensions. The CLI writes
# RLE TGA, so validate the header fields rather than a fixed payload size.
for suffix in normal_fast metric_fast; do
    python3 -I - "$out/n_${suffix}.tga" <<'EOF'
import sys
with open(sys.argv[1], "rb") as fh:
    h = fh.read(18)
assert h[12] | (h[13] << 8) == 6, "decoded width mismatch"
assert h[14] | (h[15] << 8) == 5, "decoded height mismatch"
assert h[16] == 32, "decoded TGA must keep 32-bit texels"
EOF
done

echo "normal_ldr_regression=pass"
