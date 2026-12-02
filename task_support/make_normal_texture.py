#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
#
# Generate a small, deterministic tangent-space normal texture for the
# normal-aware LDR candidate selection tests.
#
# The image is 6x5 texels, so a 4x4 ASTC block grid exercises both full blocks
# and edge blocks whose padding texels must not contribute to the metric.
#
# Content coverage:
#   * normals exactly on the unit circle (|XY| == 1), including the +/- axes;
#   * raw encodings that stay outside the unit circle after the unsigned
#     remap at 8-bit precision, exercising radial projection on the decoded
#     side (e.g. 0.80^2 + 0.70^2 == 1.13);
#   * near-pole normals with tiny XY components;
#   * clusters of near-identical normals where coordinate MSE and decoded
#     angular/shading error can rank two candidates in opposite orders.
#
# The output is an uncompressed 32-bit BGRA TGA. RGB hold the unit normal,
# alpha is opaque. All values are fixed literals or closed-form constants,
# so the file is byte-for-byte reproducible.

import math
import struct
import sys

WIDTH = 6
HEIGHT = 5

# (nx, ny) unit-length directions, rows top to bottom. nz is derived as the
# positive-hemisphere square root rather than stored as an arbitrary value.
NORMAL_XY = [
    # Row 0: unit-circle edge, including the principal axes
    [(1.0, 0.0), (0.0, 1.0),
     (math.sqrt(0.5), math.sqrt(0.5)), (-1.0, 0.0),
     (math.cos(math.radians(-30.0)), math.sin(math.radians(-30.0))),
     (math.cos(math.radians(3.0)), math.sin(math.radians(3.0)))],

    # Row 1: interior grazing normals, with close neighbors for ranking flips
    [(0.50, 0.20), (0.51, 0.19), (-0.40, 0.65),
     (0.10, -0.70), (0.60, -0.60), (-0.70, -0.55)],

    # Row 2: near-pole normals with small XY components
    [(0.02, 0.01), (-0.03, 0.02), (0.0, 0.0),
     (0.05, -0.04), (-0.01, -0.02), (0.03, 0.03)],

    # Row 3: paired gradients where channel error and shading may disagree
    [(0.75, 0.30), (0.72, 0.34), (-0.60, 0.50),
     (-0.55, 0.52), (0.20, 0.62), (0.24, 0.58)],

    # Row 4: mixed short vectors plus two raw encodings outside the unit
    # circle; this is also the edge-block row for 4x4 blocks
    [(0.33, -0.33), (-0.33, -0.33), (0.45, 0.10),
     (-0.10, 0.45), (0.80, 0.70), (-0.75, -0.72)],
]


def to_unorm8(v):
    # Match the encoder's LDR load: clamp to [0, 1], round to nearest 8-bit
    return max(0, min(255, int(round((v + 1.0) * 0.5 * 255.0))))


def write_tga(path):
    if len(NORMAL_XY) != HEIGHT or any(len(row) != WIDTH for row in NORMAL_XY):
        raise ValueError("NORMAL_XY table does not match the declared dimensions")

    header = bytearray(18)
    header[2] = 2                      # Uncompressed true-color image
    struct.pack_into("<HH", header, 12, WIDTH, HEIGHT)
    header[16] = 32                   # Bits per pixel
    header[17] = 0x28                # Top-to-bottom storage, 8 alpha bits

    pixels = bytearray()
    for row in NORMAL_XY:
        for nx, ny in row:
            nx = max(-1.0, min(1.0, nx))
            ny = max(-1.0, min(1.0, ny))
            radius_sq = nx * nx + ny * ny
            nz = math.sqrt(max(0.0, 1.0 - min(1.0, radius_sq)))
            r = to_unorm8(nx)
            g = to_unorm8(ny)
            b = to_unorm8(nz)
            pixels.extend((b, g, r, 255))   # TGA payload order is BGRA

    with open(path, "wb") as fh:
        fh.write(header)
        fh.write(pixels)


def main():
    if len(sys.argv) != 2:
        print("usage: make_normal_texture.py <output.tga>", file=sys.stderr)
        return 2
    write_tga(sys.argv[1])
    print(f"wrote {WIDTH}x{HEIGHT} deterministic normal texture: {sys.argv[1]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
