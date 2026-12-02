#!/usr/bin/env python3
"""Convert projection_demo PPM artifacts to PNG, build a labeled contact
sheet with ray color swatches, and cross-check rays.tsv against an
independent Python implementation of the documented mapping.

Usage: python3 task_support/projection_visualize.py <demo-output-dir>
Only the Python standard library is used.
"""
import math
import os
import struct
import sys
import zlib

EPS = 1e-12
PI = math.pi


# ---------------------------------------------------------------- PPM/PNG
def read_ppm(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:2] != b"P6":
        raise SystemExit("not a P6 PPM: " + path)
    i = 2
    tokens = []
    while len(tokens) < 3:
        while i < len(data) and data[i] in b" \t\n\r":
            i += 1
        if data[i:i + 1] == b"#":
            while i < len(data) and data[i] not in b"\n\r":
                i += 1
            continue
        start = i
        while i < len(data) and data[i] not in b" \t\n\r":
            i += 1
        tokens.append(data[start:i])
    width, height = (int(tokens[0]), int(tokens[1]))
    while i < len(data) and data[i] in b" \t\n\r":
        i += 1
    pixels = data[i:i + width * height * 3]
    if len(pixels) != width * height * 3:
        raise SystemExit("truncated PPM: " + path)
    return width, height, pixels


def write_png(path, width, height, rgb):
    def chunk(kind, payload):
        out = struct.pack(">I", len(payload)) + kind + payload
        return out + struct.pack(">I", zlib.crc32(kind + payload) & 0xFFFFFFFF)

    raw = bytearray()
    stride = width * 3
    for y in range(height):
        raw.append(0)  # filter type 0
        raw.extend(rgb[y * stride:(y + 1) * stride])
    png = (b"\x89PNG\r\n\x1a\n"
           + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
           + chunk(b"IEND", b""))
    with open(path, "wb") as f:
        f.write(png)


# ------------------------------------------------------- independent reference
def rot_x(v, a):
    c, s = math.cos(a), math.sin(a)
    x, y, z = v
    return (x, c * y - s * z, s * y + c * z)


def rot_y(v, a):
    c, s = math.cos(a), math.sin(a)
    x, y, z = v
    return (c * x + s * z, y, -s * x + c * z)


def rot_z(v, a):
    c, s = math.cos(a), math.sin(a)
    x, y, z = v
    return (c * x - s * y, s * x + c * y, z)


def normalize(v):
    n = math.sqrt(sum(t * t for t in v))
    return tuple(t / n for t in v)


def reference_sample(w, sc):
    """Mirror of nestegg_projection_sample() in src/nestegg.c."""
    w = normalize(w)
    v = (w[0], w[1], -w[2])  # physical (R,U,F) -> right-handed (R,U,-F)
    y = math.radians(sc["yaw"])
    p = math.radians(sc["pitch"])
    r = math.radians(sc["roll"])
    v = rot_y(v, y)          # Q^-1 step 1: Ry(+yaw)
    v = rot_x(v, -p)         # Q^-1 step 2: Rx(-pitch)
    v = rot_z(v, r)          # Q^-1 step 3: Rz(+roll)
    s = normalize((v[0], v[1], -v[2]))

    sy = max(-1.0, min(1.0, s[1]))
    lat = math.asin(sy)
    if s[1] >= 1.0 - EPS or s[1] <= -1.0 + EPS:
        u_full = 0.5
    else:
        lon = math.atan2(s[0], s[2])
        u_full = lon / (2.0 * PI) + 0.5
    v_full = 0.5 - lat / PI

    t, b = sc["crop_t"], sc["crop_b"]
    l, rr = sc["crop_l"], sc["crop_r"]
    W, H = sc["W"], sc["H"]
    pt, pb, pl, pr = sc["pix_t"], sc["pix_b"], sc["pix_l"], sc["pix_r"]

    if l == 0.0 and rr == 0.0:
        hcov = True
        uc = 0.0 if u_full >= 1.0 else u_full
        hbnd = 0
    else:
        lo, hi = l, 1.0 - rr
        u_use = u_full
        hcov = lo - EPS <= u_full <= hi + EPS
        seam = abs(u_full) <= EPS or abs(u_full - 1.0) <= EPS
        hbnd = 0
        if seam and not hcov:
            u_alt = 1.0 if u_full <= 0.5 else 0.0
            if lo - EPS <= u_alt <= hi + EPS:
                hcov = True
                u_use = u_alt
        uc = (u_use - lo) / (hi - lo)
        if hcov:
            uc = max(0.0, min(1.0, uc))
            if abs(u_use - lo) <= EPS or abs(u_use - hi) <= EPS:
                hbnd = 1

    vlo, vhi = t, 1.0 - b
    vcov = vlo - EPS <= v_full <= vhi + EPS
    vc = (v_full - vlo) / (vhi - vlo)
    vbnd = 0
    if vcov:
        vc = max(0.0, min(1.0, vc))
        if abs(v_full - vlo) <= EPS or abs(v_full - vhi) <= EPS:
            vbnd = 1

    covered = hcov and vcov
    u_tex = (pl + uc * (W - pl - pr)) / W
    v_tex = (pt + vc * (H - pt - pb)) / H
    boundary = 1 if covered and (hbnd or vbnd) else 0
    return u_tex, v_tex, int(covered), boundary


def load_tsv(path):
    with open(path, newline="") as f:
        lines = [ln.rstrip("\n") for ln in f if ln.strip()]
    header = lines[0].split("\t")
    rows = [dict(zip(header, ln.split("\t"))) for ln in lines[1:]]
    return header, rows


def crosscheck(directory):
    _, scen_rows = load_tsv(os.path.join(directory, "scenarios.tsv"))
    scenarios = {}
    for row in scen_rows:
        scenarios[row["id"]] = {
            "W": int(row["W"]), "H": int(row["H"]),
            "pix_t": int(row["pix_t"]), "pix_b": int(row["pix_b"]),
            "pix_l": int(row["pix_l"]), "pix_r": int(row["pix_r"]),
            "crop_t": float(row["crop_t"]), "crop_b": float(row["crop_b"]),
            "crop_l": float(row["crop_l"]), "crop_r": float(row["crop_r"]),
            "yaw": float(row["yaw"]), "pitch": float(row["pitch"]),
            "roll": float(row["roll"]),
        }
    _, rays = load_tsv(os.path.join(directory, "rays.tsv"))
    checked = 0
    for row in rays:
        sc = scenarios[row["scenario"]]
        w = (float(row["wx"]), float(row["wy"]), float(row["wz"]))
        eu, ev, ec, eb = reference_sample(w, sc)
        gu, gv = float(row["u"]), float(row["v"])
        gc, gb = int(row["covered"]), int(row["boundary"])
        if (abs(eu - gu) > 1e-9 or abs(ev - gv) > 1e-9 or
                ec != gc or eb != gb):
            raise SystemExit(
                "CROSSCHECK MISMATCH %s/%s: tsv=(%.12f,%.12f,%d,%d) "
                "ref=(%.12f,%.12f,%d,%d)"
                % (row["scenario"], row["ray"], gu, gv, gc, gb,
                   eu, ev, ec, eb))
        checked += 1
    print("CROSSCHECK_OK %d ray rows match independent Python reference" % checked)
    return rays


# ---------------------------------------------------------------- bitmap font
FONT = {
"A": [".###.", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"],
"B": ["####.", "#...#", "#...#", "####.", "#...#", "#...#", "####."],
"C": [".####", "#....", "#....", "#....", "#....", "#....", ".####"],
"D": ["####.", "#...#", "#...#", "#...#", "#...#", "#...#", "####."],
"E": ["#####", "#....", "#....", "####.", "#....", "#....", "#####"],
"F": ["#####", "#....", "#....", "####.", "#....", "#....", "#...."],
"G": [".####", "#....", "#....", "#.###", "#...#", "#...#", ".###."],
"H": ["#...#", "#...#", "#...#", "#####", "#...#", "#...#", "#...#"],
"I": ["#####", "..#..", "..#..", "..#..", "..#..", "..#..", "#####"],
"J": ["..###", "...#.", "...#.", "...#.", "#..#.", "#..#.", ".##.."],
"K": ["#...#", "#..#.", "#.#..", "##...", "#.#..", "#..#.", "#...#"],
"L": ["#....", "#....", "#....", "#....", "#....", "#....", "#####"],
"M": ["#...#", "##.##", "#.#.#", "#.#.#", "#...#", "#...#", "#...#"],
"N": ["#...#", "##..#", "#.#.#", "#..##", "#...#", "#...#", "#...#"],
"O": [".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."],
"P": ["####.", "#...#", "#...#", "####.", "#....", "#....", "#...."],
"Q": [".###.", "#...#", "#...#", "#...#", "#.#.#", "#..#.", ".##.#"],
"R": ["####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#"],
"S": [".####", "#....", "#....", ".###.", "....#", "....#", "####."],
"T": ["#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."],
"U": ["#...#", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."],
"V": ["#...#", "#...#", "#...#", "#...#", "#...#", ".#.#.", "..#.."],
"W": ["#...#", "#...#", "#...#", "#.#.#", "#.#.#", "##.##", "#...#"],
"X": ["#...#", "#...#", ".#.#.", "..#..", ".#.#.", "#...#", "#...#"],
"Y": ["#...#", "#...#", ".#.#.", "..#..", "..#..", "..#..", "..#.."],
"Z": ["#####", "....#", "...#.", "..#..", ".#...", "#....", "#####"],
"0": [".###.", "#..##", "#.#.#", "##..#", "#...#", "#...#", ".###."],
"1": ["..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###."],
"2": [".###.", "#...#", "....#", "...#.", "..#..", ".#...", "#####"],
"3": ["#####", "...#.", "..#..", "...#.", "....#", "#...#", ".###."],
"4": ["...#.", "..##.", ".#.#.", "#..#.", "#####", "...#.", "...#."],
"5": ["#####", "#....", "####.", "....#", "....#", "#...#", ".###."],
"6": ["..##.", ".#...", "#....", "####.", "#...#", "#...#", ".###."],
"7": ["#####", "....#", "...#.", "..#..", ".#...", ".#...", ".#..."],
"8": [".###.", "#...#", "#...#", ".###.", "#...#", "#...#", ".###."],
"9": [".###.", "#...#", "#...#", ".####", "....#", "...#.", ".##.."],
" ": ["....."] * 7,
"-": [".....", ".....", ".....", "#####", ".....", ".....", "....."],
"+": [".....", "..#..", "..#..", "#####", "..#..", "..#..", "....."],
".": [".....", ".....", ".....", ".....", ".....", ".##..", ".##.."],
":": [".....", ".##..", ".##..", ".....", ".##..", ".##..", "....."],
"/": ["....#", "...#.", "...#.", "..#..", ".#...", ".#...", "#...."],
"_": [".....", ".....", ".....", ".....", ".....", ".....", "#####"],
"=": [".....", ".....", "#####", ".....", "#####", ".....", "....."],
"(": ["..#..", ".#...", "#....", "#....", "#....", ".#...", "..#.."],
")": ["..#..", "...#.", "....#", "....#", "....#", "...#.", "..#.."],
",": [".....", ".....", ".....", ".....", ".##..", ".##..", ".#..."],
"%": ["##..#", "##.#.", "...#.", "..#..", ".#...", "#.##.", "#..##"],
}


class Canvas:
    def __init__(self, width, height, bg=(245, 246, 250)):
        self.w = width
        self.h = height
        self.rgb = bytearray([bg[0], bg[1], bg[2]]) * (width * height)

    def px(self, x, y, color):
        if 0 <= x < self.w and 0 <= y < self.h:
            i = (y * self.w + x) * 3
            self.rgb[i:i + 3] = bytes(color)

    def rect(self, x, y, w, h, color):
        for yy in range(y, y + h):
            for xx in range(x, x + w):
                self.px(xx, yy, color)

    def paste(self, ppm, x, y):
        w, h, pix = ppm
        for yy in range(h):
            for xx in range(w):
                self.px(x + xx, y + yy, pix[(yy * w + xx) * 3:(yy * w + xx) * 3 + 3])

    def text(self, x, y, text, scale=1, color=(20, 22, 30)):
        cx = x
        for ch in text.upper():
            glyph = FONT.get(ch, FONT[" "])
            for row, line in enumerate(glyph):
                for col, bit in enumerate(line):
                    if bit == "#":
                        for sy in range(scale):
                            for sx in range(scale):
                                self.px(cx + col * scale + sx,
                                        y + row * scale + sy, color)
            cx += 6 * scale

    def text_width(self, text, scale=1):
        return len(text) * 6 * scale


def build_contact_sheet(directory, rays):
    ids = ["01_full360", "02_partial", "03_pose3", "04_stacked"]
    short = {
        "01_full360": "S1 FULL 360",
        "02_partial": "S2 SPHERICAL CROP ONLY",
        "03_pose3": "S3 YAW33 PITCH-12 ROLL18",
        "04_stacked": "S4 CROP + PIXELCROP + POSE",
    }
    ray_names = []
    for row in rays:
        if row["scenario"] == ids[0] and row["ray"] not in ray_names:
            ray_names.append(row["ray"])

    ppms = {}
    for sid in ids:
        ppms[("grid", sid)] = read_ppm(os.path.join(directory, "grid_%s.ppm" % sid))
        view_files = [f for f in os.listdir(directory)
                      if f.startswith("view_%s_" % sid) and f.endswith(".ppm")]

        def view_key(fname):
            tail = fname[len("view_%s_scroll" % sid):-4]
            parts = tail.split("_fov")
            scroll = float(parts[0])
            fov = float(parts[1]) if len(parts) > 1 else 90.0
            return (scroll, 0 if fov <= 90.5 else 1, fov)

        view_files.sort(key=view_key)
        ppms[("views", sid)] = [(f, read_ppm(os.path.join(directory, f))) for f in view_files]

    margin = 18
    gap = 14
    swatch = 20
    swatch_gap = 6
    title_h = 46
    label_h = 22
    caption_h = 16
    swatch_h = 30

    row_heights = {}
    row_widths = {}
    for sid in ids:
        gw, gh, _ = ppms[("grid", sid)]
        views = ppms[("views", sid)]
        vh = max(v[1][1] for v in views) if views else 0
        content_h = max(gh, vh)
        row_heights[sid] = label_h + content_h + caption_h + swatch_h + gap
        views_w = sum(v[1][0] for v in views) + gap * max(0, len(views) - 1)
        row_widths[sid] = gw + gap + views_w

    width = margin * 2 + max(row_widths.values())
    legend_h = 24 + ((len(ray_names) + 1) // 2) * 14 + 10
    height = margin + title_h + sum(row_heights.values()) + legend_h + margin

    canvas = Canvas(width, height)
    y = margin + title_h
    ray_index = {name: i for i, name in enumerate(ray_names)}

    canvas.text(margin, margin + 2,
                "NESTEGG EQUIRECTANGULAR PROJECTION - RAY SAMPLING DEMO",
                scale=2, color=(12, 18, 40))
    canvas.text(margin, margin + 22,
                "COLORED LAT/LON GRID  +  RAY MARKERS  +  CPU RAY-TRACE VIEWS  +  SAMPLED RGB SWATCHES",
                scale=1, color=(70, 74, 92))

    for sid in ids:
        gw, gh, _ = ppms[("grid", sid)]
        views = ppms[("views", sid)]
        canvas.text(margin, y, short[sid], scale=2, color=(10, 40, 90))
        content_y = y + label_h
        canvas.paste(ppms[("grid", sid)], margin, content_y)

        vx = margin + gw + gap
        for fname, vppm in views:
            vw, vh, _ = vppm
            canvas.paste(vppm, vx, content_y)
            tail = fname[len("view_%s_scroll" % sid):-4]
            parts = tail.split("_fov")
            caption = "VIEW SCROLL %s" % parts[0]
            if len(parts) > 1:
                caption += " FOV %s" % parts[1]
            canvas.text(vx, content_y + vh + 3, caption,
                        scale=1, color=(60, 64, 84))
            vx += vw + gap

        # Ray color swatches for this scenario, in the shared ray order.
        sy = content_y + max(gh, max((v[1][1] for v in views), default=0)) + caption_h
        for row in rays:
            if row["scenario"] != sid:
                continue
            idx = ray_index[row["ray"]]
            sx = margin + idx * (swatch + swatch_gap)
            if int(row["covered"]):
                color = (int(row["r"]), int(row["g"]), int(row["b"]))
            else:
                color = (200, 40, 200)  # magenta = direction outside coverage
            canvas.rect(sx, sy, swatch, swatch, color)
            canvas.rect(sx, sy, swatch, 1, (0, 0, 0))
            canvas.rect(sx, sy + swatch - 1, swatch, 1, (0, 0, 0))
            canvas.rect(sx, sy, 1, swatch, (0, 0, 0))
            canvas.rect(sx + swatch - 1, sy, 1, swatch, (0, 0, 0))
            canvas.text(sx + 6, sy + 6, str(idx + 1), scale=1,
                        color=(255, 255, 255) if sum(color) < 420 else (0, 0, 0))
        y += row_heights[sid]

    # Legend for the swatch numbers.
    ly = y + 4
    canvas.text(margin, ly, "SWATCH INDEX -> RAY (MAGENTA = OUTSIDE MATERIAL COVERAGE):",
                scale=1, color=(10, 40, 90))
    ly += 16
    for i, name in enumerate(ray_names):
        col = i % 2
        row = i // 2
        lx = margin + col * (width // 2)
        canvas.text(lx, ly + row * 14, "%2d %s" % (i + 1, name.replace("_", "-").upper()),
                    scale=1, color=(30, 34, 50))

    out_png = os.path.join(directory, "contact_sheet.png")
    write_png(out_png, canvas.w, canvas.h, bytes(canvas.rgb))
    print("CONTACT_SHEET %s (%dx%d)" % (out_png, canvas.w, canvas.h))


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: projection_visualize.py <demo-output-dir>")
    directory = sys.argv[1]
    if not os.path.isdir(directory):
        raise SystemExit("no such directory: " + directory)

    for fname in sorted(os.listdir(directory)):
        if fname.endswith(".ppm"):
            ppm = read_ppm(os.path.join(directory, fname))
            png_path = os.path.join(directory, fname[:-4] + ".png")
            write_png(png_path, ppm[0], ppm[1], ppm[2])
    print("PPM->PNG conversion complete")

    rays = crosscheck(directory)
    build_contact_sheet(directory, rays)
    print("PROJECTION_VISUALIZE_OK")


if __name__ == "__main__":
    main()
