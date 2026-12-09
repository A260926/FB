#!/usr/bin/env python3
"""Relative L2 mismatch between two SU trace files with identical geometry.

usage: su_compare.py test.su reference.su
"""
import struct
import sys
from array import array


def read_su(path):
    with open(path, "rb") as fh:
        data = fh.read()
    ns = struct.unpack_from("<H", data, 114)[0]
    size = 240 + 4 * ns
    out = []
    for off in range(0, len(data) - size + 1, size):
        tr = array("f")
        tr.frombytes(data[off + 240:off + size])
        out.append(tr)
    return out


def main():
    a, b = read_su(sys.argv[1]), read_su(sys.argv[2])
    if len(a) != len(b) or any(len(x) != len(y) for x, y in zip(a, b)):
        sys.exit("trace geometry differs")
    num = sum((p - q) ** 2 for x, y in zip(a, b) for p, q in zip(x, y))
    den = sum(q * q for y in b for q in y)
    print(f"{(num / den) ** 0.5:.3e}")


if __name__ == "__main__":
    main()
