#!/usr/bin/env python3
"""Independent reference for GLM_GTX_color_encoding_config.

Pure standard-library implementation of the same color pipeline: primaries to
RGB/XYZ, Bradford white point adaptation, sRGB transfer with sign-preserving
out-of-domain extension and premultiplied alpha handling. Its printed values are
checked against the GLM implementation in test/gtx/gtx_color_encoding_config.cpp.
Run with: python3 -I task_support/reference_color_encoding.py
"""
import math


def xy_to_xyz(xy):
    x, y = xy
    return (x / y, 1.0, (1.0 - x - y) / y)


def mat_identity():
    return [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]]


def mat_col(a, b, c):
    # a, b, c are column vectors
    return [list(a), list(b), list(c)]


def mat_mul(a, b):
    return [[sum(a[k][j] * b[i][k] for k in range(3)) for j in range(3)]
            for i in range(3)]


def mat_vec(m, v):
    return tuple(sum(m[k][i] * v[k] for k in range(3)) for i in range(3))


def mat_inverse(m):
    def det3(x):
        # x[column][row] storage
        return (x[0][0] * (x[1][1] * x[2][2] - x[1][2] * x[2][1])
                - x[0][1] * (x[1][0] * x[2][2] - x[1][2] * x[2][0])
                + x[0][2] * (x[1][0] * x[2][1] - x[1][1] * x[2][0]))
    d = det3(m)
    c = [[0.0] * 3 for _ in range(3)]
    for i in range(3):  # output storage column (M column index, cofactor row)
        for j in range(3):  # output storage row (M row index, cofactor column)
            # Cofactor of M at (row i, col j): delete that row and column.
            kept_cols = [m[c] for c in range(3) if c != j]
            minor = [[col[r] for r in range(3) if r != i] for col in kept_cols]
            cof = ((-1.0) ** (i + j)) * (minor[0][0] * minor[1][1]
                                         - minor[1][0] * minor[0][1])
            c[i][j] = cof / d  # inverse[column i][row j]
    assert all(abs(mat_vec(mat_mul(m, c), v)[n] - v[n]) < 1e-12
               for v in ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0))
               for n in range(3))
    return c


def rgb_to_xyz_matrix(prim):
    r = xy_to_xyz(prim["red"])
    g = xy_to_xyz(prim["green"])
    b = xy_to_xyz(prim["blue"])
    w = xy_to_xyz(prim["white"])
    basis = mat_col(r, g, b)
    ratios = mat_vec(mat_inverse(basis), w)
    scale = mat_col((ratios[0], 0, 0), (0, ratios[1], 0), (0, 0, ratios[2]))
    return mat_mul(basis, scale), w


BRADFORD = [
    [0.8951, -0.7502, 0.0389],
    [0.2664, 1.7135, -0.0685],
    [-0.1614, 0.0367, 1.0296],
]
BRADFORD_INV = [
    [0.9869929, 0.4323053, -0.0085287],
    [-0.1470543, 0.5183603, 0.0400428],
    [0.1599627, 0.0492912, 0.9684867],
]


def bradford_adaptation(src_white, dst_white):
    src_cone = mat_vec(BRADFORD, src_white)
    dst_cone = mat_vec(BRADFORD, dst_white)
    s = tuple(dst_cone[i] / src_cone[i] for i in range(3))
    diag = mat_col((s[0], 0, 0), (0, s[1], 0), (0, 0, s[2]))
    return mat_mul(mat_mul(BRADFORD_INV, diag), BRADFORD)


def build(src, dst, adapt=True):
    src_m, src_w = rgb_to_xyz_matrix(src)
    dst_m, dst_w = rgb_to_xyz_matrix(dst)
    adapted = src_m
    if adapt and src["white"] != dst["white"]:
        adapted = mat_mul(bradford_adaptation(src_w, dst_w), src_m)
    return mat_mul(mat_inverse(dst_m), adapted), adapted, mat_inverse(dst_m)


def srgb_decode(v):
    mag = abs(v)
    if mag <= 0.04045:
        lin = mag / 12.92
    else:
        lin = ((mag + 0.055) / 1.055) ** 2.4
    return math.copysign(lin, v)


def srgb_encode(v):
    # Exponent mirrors the GLM legacy curve (0.41666, not the rounded 1/2.4).
    mag = abs(v)
    if mag <= 0.0031308:
        enc = 12.92 * mag
    else:
        enc = 1.055 * mag ** 0.41666 - 0.055
    return math.copysign(enc, v)


def transfer(v, mode, decode):
    if mode == "linear":
        return v
    return srgb_decode(v) if decode else srgb_encode(v)


SRGB_D65 = {
    "red": (0.6400, 0.3300), "green": (0.3000, 0.6000),
    "blue": (0.1500, 0.0600), "white": (0.3127, 0.3290),
}
# ROMM / ProPhoto RGB, D50 reference white.
PROPHOTO_D50 = {
    "red": (0.734699, 0.265301), "green": (0.159597, 0.840403),
    "blue": (0.036598, 0.000105), "white": (0.34567, 0.35850),
}
# Display P3, same D65 white as sRGB but different primaries.
P3_D65 = {
    "red": (0.6800, 0.3200), "green": (0.2650, 0.6900),
    "blue": (0.1550, 0.0600), "white": (0.3127, 0.3290),
}


def show(name, m):
    flat = [m[c][r] for c in range(3) for r in range(3)]
    print(name, "=")
    print("    " + ", ".join(repr(x) for x in flat))


def main():
    m_adapt, adapted, dst_inv = build(SRGB_D65, PROPHOTO_D50, True)
    m_noadapt, _, _ = build(SRGB_D65, PROPHOTO_D50, False)
    m_same_white, _, _ = build(SRGB_D65, P3_D65, True)
    src_rgbxyz, src_w = rgb_to_xyz_matrix(SRGB_D65)

    show("srgb_d65_rgb_to_xyz", src_rgbxyz)
    show("srgb_d65_adapted_to_d50_rgb_to_xyz", adapted)
    show("srgb_d65_to_prophoto_d50_linear", m_adapt)
    show("srgb_d65_to_prophoto_d50_no_adapt", m_noadapt)
    show("srgb_d65_to_p3_d65_linear", m_same_white)

    # White points: adapting must send (1,1,1) to the target white (1,1,1).
    print("adapted white in target =", mat_vec(m_adapt, (1.0, 1.0, 1.0)))
    print("no-adapt white in target =", mat_vec(m_noadapt, (1.0, 1.0, 1.0)))

    # Round trip through the inverse transform.
    inv_adapt, _, _ = build(PROPHOTO_D50, SRGB_D65, True)
    sample = (0.8, 0.25, 0.12)
    print("roundtrip sample =", mat_vec(inv_adapt, mat_vec(m_adapt, sample)))

    # Encoded color: sRGB D65 storage -> linear ProPhoto D50 storage (linear).
    encoded = (0.7, 0.4, 0.2)
    lin = tuple(srgb_decode(v) for v in encoded)
    print("encoded srgb->linear prophoto =", mat_vec(m_adapt, lin))

    # Out of domain transfer behavior.
    print("srgb decode(-0.7) =", repr(srgb_decode(-0.7)))
    print("srgb decode(1.6) =", repr(srgb_decode(1.6)))
    print("srgb encode(-0.5) =", repr(srgb_encode(-0.5)))
    print("srgb encode(1.8) =", repr(srgb_encode(1.8)))
    print("srgb roundtrip -1.3 =", repr(srgb_decode(srgb_encode(-1.3))))

    # Premultiplied RGBA: associated sRGB input, associated linear output.
    rgba = (0.35, 0.2, 0.1, 0.5)
    a = rgba[3]
    straight = tuple(rgba[i] / a for i in range(3))
    straight_lin = tuple(srgb_decode(v) for v in straight)
    out_straight = mat_vec(m_adapt, straight_lin)
    out_assoc = tuple(v * a for v in out_straight)
    print("associated rgba out =", out_assoc + (a,))

    # Half-transparent edge blended over a backdrop in the target space.
    fg = (0.35, 0.2, 0.1, 0.5)
    bg = (0.9, 0.9, 0.95, 1.0)
    fg_lin = mat_vec(m_adapt, tuple(srgb_decode(fg[i]) for i in range(3)))
    bg_lin = mat_vec(m_adapt, tuple(srgb_decode(bg[i]) for i in range(3)))
    blended = tuple(fg[3] * fg_lin[i] + (1.0 - fg[3]) * bg_lin[i] for i in range(3))
    print("blended edge linear =", blended)


if __name__ == "__main__":
    main()
