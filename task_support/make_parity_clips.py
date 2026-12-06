#!/usr/bin/env python3
"""Generate the row-parity colour DV clips used by field_test.

The shipped fixtures (ntsc.dv / pal.dv) are vertically-striped and
constant down the rows, so they cannot exercise display-row parity.  This
script paints a 2 (row parity) x 4 (horizontal zone) RGB pattern into
PPM images and encodes one legal DV frame per standard with ffmpeg's DV
encoder:

  parity_ntsc.dv  720x480  525/60  4:1:1  (120000 bytes)
  parity_pal.dv    720x576  625/50  4:2:0  (144000 bytes)

The generated files are committed next to the attached fixtures so the
test suite runs without regenerating them; run this script to rebuild
them (requires ffmpeg on PATH).
"""
import os
import subprocess
import sys
import tempfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FIX = os.path.join(REPO, "task_support", "fixtures")
W = 720

EVEN_PAL = [(255, 255, 0), (255, 128, 0), (0, 255, 255), (255, 0, 255)]
ODD_PAL = [(0, 0, 128), (128, 0, 0), (0, 128, 0), (128, 0, 128)]


def write_ppm(path, height):
    with open(path, "wb") as f:
        f.write(f"P6\n{W} {height}\n255\n".encode("ascii"))
        row = bytearray(W * 3)
        for y in range(height):
            pal = ODD_PAL if (y & 1) else EVEN_PAL
            for x in range(W):
                r, g, b = pal[x // 180]  # four 180px zones; x=704..719 -> zone 3
                i = x * 3
                row[i], row[i + 1], row[i + 2] = r, g, b
            f.write(row)


def encode(ppm, out_dv, pix_fmt, height):
    cmd = [
        "ffmpeg", "-hide_banner", "-loglevel", "error", "-y",
        "-i", ppm,
        "-frames:v", "1",
        "-c:v", "dvvideo",
        "-pix_fmt", pix_fmt,
        "-f", "dv",
        out_dv,
    ]
    print("+", " ".join(cmd))
    subprocess.run(cmd, check=True)
    size = os.path.getsize(out_dv)
    expected = 120000 if height == 480 else 144000
    if size != expected:
        print(f"warning: {out_dv} size {size} != expected DV frame {expected}",
              file=sys.stderr)


def main():
    if not os.path.exists(os.path.join(FIX, "ntsc.dv")):
        print("run from the repository checkout (task_support/fixtures exists)",
              file=sys.stderr)
        return 2
    with tempfile.TemporaryDirectory(prefix="parity-clips-") as td:
        ntsc_ppm = os.path.join(td, "parity_ntsc.ppm")
        pal_ppm = os.path.join(td, "parity_pal.ppm")
        write_ppm(ntsc_ppm, 480)
        write_ppm(pal_ppm, 576)
        encode(ntsc_ppm, os.path.join(FIX, "parity_ntsc.dv"), "yuv411p", 480)
        encode(pal_ppm, os.path.join(FIX, "parity_pal.dv"), "yuv420p", 576)
    for name in ("parity_ntsc.dv", "parity_pal.dv"):
        p = os.path.join(FIX, name)
        print(f"PARITY_CLIP {p} bytes={os.path.getsize(p)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
