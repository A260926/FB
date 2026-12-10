#!/usr/bin/env python3
"""Compares the peak RSS of the full ILUT+BiCGStab solve with that of the bare matrix.

Both numbers are produced by separate runs of build/ilut_acceptance (modes 6 and 5), because the
peak resident set size of a process is monotonic and cannot be sampled in a decreasing order.
Exits non-zero if the full solve exceeds 5x the memory of the bare matrix.
"""
import re
import sys


def peak_mib(path):
    with open(path) as handle:
        text = handle.read()
    match = re.search(r"=\s*([0-9.]+)\s*MiB", text)
    if not match:
        raise SystemExit("could not parse a peak RSS value from '%s'" % path)
    return float(match.group(1))


def main():
    if len(sys.argv) != 3:
        raise SystemExit("usage: check_memory_ratio.py <matrix-only output> <full-solve output>")
    matrix = peak_mib(sys.argv[1])
    full = peak_mib(sys.argv[2])
    ratio = full / matrix
    verdict = "PASS" if ratio <= 5.0 else "FAIL"
    print("  matrix only: %.1f MiB, full solve: %.1f MiB, ratio: %.2f  [%s]" % (matrix, full, ratio, verdict))
    return 0 if ratio <= 5.0 else 1


if __name__ == "__main__":
    sys.exit(main())
