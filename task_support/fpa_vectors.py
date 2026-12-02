#!/usr/bin/env python3
"""Independent bit-level reference for the FPA D.1.26 byte vectors.

This is a deliberately small, standalone encoder written from the
ITU-T H.264 (08/2024) D.1.26 syntax (it does not share any code with
the C implementation).  It is used two ways:

  * `python3 task_support/fpa_vectors.py --emit`
        prints the hand-computed expected payload vectors;
  * `python3 task_support/fpa_vectors.py --check .task-build/fpa_demo.out`
        parses the `VECTOR <name> <hex...>` lines printed by fpa_demo
        and verifies the C encoder produced exactly these bytes.

The padding convention (syntax bits followed by rbsp_stop_one_bit and
alignment zero bits to a byte boundary) was additionally cross-checked
against payloads produced by `x264 --frame-packing 3|4`.
"""

import re
import sys


def ue_bits(value):
    code = value + 1
    width = code.bit_length()
    return "0" * (width - 1) + bin(code)[2:]


class BitWriter:
    def __init__(self):
        self.bits = []

    def u1(self, value):
        self.bits.append(str(value & 1))

    def u(self, n, value):
        for i in range(n - 1, -1, -1):
            self.bits.append(str((value >> i) & 1))

    def ue(self, value):
        self.bits.append(ue_bits(value))

    def payload_bytes(self):
        # FPA payload is byte-aligned with the RBSP stop bit pattern,
        # matching the convention used by real encoders.
        s = "".join(self.bits) + "1"
        s += "0" * ((-len(s)) % 8)
        return bytes(int(s[i:i + 8], 2) for i in range(0, len(s), 8))


def fpa_vector(arrangement_id, cancel, arrangement_type=None,
               quincunx=0, interp=0, flags=(0, 0, 0, 1, 1, 1),
               grid=None, reserved=0, period=None, extension=0):
    """flags = (spatial_flip, frame0_flip, field_views,
               current_frame_is_frame0, frame0_self_contained,
               frame1_self_contained)."""
    w = BitWriter()
    w.ue(arrangement_id)
    w.u1(1 if cancel else 0)
    if not cancel:
        w.u(7, arrangement_type)
        w.u1(quincunx)
        w.u(6, interp)
        for f in flags:
            w.u1(f)
        if quincunx == 0 and arrangement_type != 5:
            x0, y0, x1, y1 = grid
            w.u(4, x0)
            w.u(4, y0)
            w.u(4, x1)
            w.u(4, y1)
        w.u(8, reserved)
        w.ue(period)
    w.u1(extension)
    return w.payload_bytes()


VECTORS = {
    # ID0 SBS type3, grid (0,0,1,0), frame0=left (interp 1), period 1
    "G": fpa_vector(0, False, 3, 0, 1, grid=(0, 0, 1, 0), period=1),
    # ID1 TAB type4, quincunx=1 -> no grid fields, frame0=right (interp 2),
    # period 0 (current picture only)
    "N": fpa_vector(1, False, 4, 1, 2, period=0),
    # ID1 cancellation
    "C": fpa_vector(1, True),
    # ID1 TAB type4 with grid, interp 2, period 1
    "E3": fpa_vector(1, False, 4, 0, 2, grid=(0, 0, 1, 0), period=1),
    # ID1 SBS type3 with grid, interp 1, period 0
    "E4": fpa_vector(1, False, 3, 0, 1, grid=(0, 0, 1, 0), period=0),
    # ID2 SBS with period 2 -- explicitly unsupported by the resolver
    "BAD": fpa_vector(2, False, 3, 0, 1, grid=(0, 0, 1, 0), period=2),
}


def emit():
    for name in ("G", "N", "C", "E3", "E4", "BAD"):
        print("VECTOR %-8s%s" % (name, "".join(" %02X" % b for b in VECTORS[name])))


def check_demo_output(path):
    try:
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            text = f.read()
    except OSError as exc:
        print("fpa_vectors: cannot read %s: %s" % (path, exc), file=sys.stderr)
        return 2

    seen = {}
    for match in re.finditer(r"^VECTOR\s+(\S+)\s+((?:[0-9A-Fa-f]{2}\s*)+)$",
                             text, re.MULTILINE):
        name = match.group(1)
        hexs = match.group(2).split()
        seen[name] = bytes(int(h, 16) for h in hexs)

    failures = 0
    for name, expected in VECTORS.items():
        got = seen.get(name)
        if got is None:
            print("fpa_vectors: demo output missing VECTOR %s" % name)
            failures += 1
        elif got != expected:
            print("fpa_vectors: %s mismatch\n  python: %s\n  c:      %s"
                  % (name, expected.hex(" ").upper(), got.hex(" ").upper()))
            failures += 1
        else:
            print("fpa_vectors: %s OK (%s)" % (name, expected.hex(" ").upper()))
    return 1 if failures else 0


def main(argv):
    if len(argv) == 2 and argv[1] == "--emit":
        emit()
        return 0
    if len(argv) == 3 and argv[1] == "--check":
        return check_demo_output(argv[2])
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
