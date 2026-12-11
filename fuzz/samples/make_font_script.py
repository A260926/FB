#!/usr/bin/env python3
"""Write an .ass script carrying pseudo-random embedded font payloads.

usage: make_font_script.py OUT.ass SIZE[,SIZE...] [--cut]

Each SIZE is the decoded byte length of one embedded font.  The payload is
encoded the way subtitle authoring tools store attachments in the [Fonts]
section (6 bits per character, offset 33, 80 characters per line).
--cut drops the last character of the final font, as seen in files that
were truncated while being copied.
"""
import random
import sys


def encode(data):
    out = bytearray()
    full = len(data) - len(data) % 3
    for i in range(0, full, 3):
        v = (data[i] << 16) | (data[i + 1] << 8) | data[i + 2]
        out += bytes(((v >> s) & 63) + 33 for s in (18, 12, 6, 0))
    rest = len(data) % 3
    if rest:
        v = data[full] << 16
        if rest == 2:
            v |= data[full + 1] << 8
        out += bytes(((v >> s) & 63) + 33 for s in (18, 12, 6)[: rest + 1])
    return bytes(out)


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    sizes = [int(x) for x in sys.argv[2].split(",")]
    cut = "--cut" in sys.argv[3:]
    rnd = random.Random(1)
    lines = [b"[Script Info]", b"ScriptType: v4.00+", b"PlayResX: 640",
             b"PlayResY: 360", b"", b"[Fonts]"]
    for k, n in enumerate(sizes):
        enc = encode(rnd.randbytes(n))
        if cut and k == len(sizes) - 1:
            enc = enc[:-1]
        lines.append(b"fontname: sample%d_0.ttf" % k)
        lines += [enc[i:i + 80] for i in range(0, len(enc), 80)]
    lines += [b"", b"[Events]",
              b"Format: Layer, Start, End, Style, Name, MarginL, MarginR, "
              b"MarginV, Effect, Text",
              b"Dialogue: 0,0:00:00.00,0:00:05.00,Default,,0,0,0,,sample"]
    with open(sys.argv[1], "wb") as f:
        f.write(b"\n".join(lines) + b"\n")


if __name__ == "__main__":
    main()
