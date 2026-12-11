#!/usr/bin/env python3
"""
Verification harness for the serial LULESH region-independence fixes.

For every (mesh size, region count, balance, cost, iteration cap) combo it
runs the given binary, parses the summary, and compares the multi-region run
against the single-region reference for the same mesh size and iteration cap:

  * iteration count must be identical
  * relative energy difference must be <= ENERGY_TOL (2e-6 required)
  * MaxRelDiff symmetry metric must be <= RELDIFF_TOL (1e-8 required)

In practice the fixed code is expected to be bit-identical (rel diff == 0).
"""
import argparse
import re
import subprocess
import sys

ENERGY_TOL = 2.0e-6
RELDIFF_TOL = 1.0e-8

ITER_RE = re.compile(r"Iteration count\s*=\s*(\d+)")
ENERGY_RE = re.compile(r"Final Origin Energy\s*=\s*([0-9.eE+-]+)")
REL_RE = re.compile(r"MaxRelDiff\s*=\s*([0-9.eE+-]+)")


def run_case(binary, size, regions, balance, cost, iters):
    args = [binary, "-s", str(size), "-r", str(regions)]
    if balance is not None:
        args += ["-b", str(balance)]
    if cost is not None:
        args += ["-c", str(cost)]
    if iters is not None:
        args += ["-i", str(iters)]
    proc = subprocess.run(args, capture_output=True, text=True)
    out = proc.stdout + proc.stderr
    if proc.returncode != 0:
        return None, f"exit={proc.returncode}\n{out[-400:]}"
    mi = ITER_RE.search(out)
    me = ENERGY_RE.search(out)
    mr = REL_RE.search(out)
    if not (mi and me and mr):
        return None, f"parse failure\n{out[-400:]}"
    return {
        "iter": int(mi.group(1)),
        "energy": float(me.group(1)),
        "reldiff": float(mr.group(1)),
    }, None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("binary")
    ap.add_argument("--sizes", default="10,12,16")
    ap.add_argument("--regions", default="7,11,40")
    ap.add_argument("--balances", default="1,2,4")
    ap.add_argument("--costs", default="1,2,3")
    ap.add_argument("--iters", default="20,50")
    ap.add_argument("--full-sizes", default="10,16",
                    help="mesh sizes also run to natural completion (no -i)")
    args = ap.parse_args()

    sizes = [int(x) for x in args.sizes.split(",")]
    regions = [int(x) for x in args.regions.split(",")]
    balances = [int(x) for x in args.balances.split(",")]
    costs = [int(x) for x in args.costs.split(",")]
    iters = [int(x) for x in args.iters.split(",")]
    full_sizes = [int(x) for x in args.full_sizes.split(",")] if args.full_sizes else []

    failures = []
    n_cases = 0
    identical = 0

    # Single-region references keyed by (size, iters)
    refs = {}
    for s in sizes:
        for i in iters:
            ref, err = run_case(args.binary, s, 1, None, None, i)
            if err:
                print(f"REF FAIL s={s} i={i}: {err}")
                return 2
            refs[(s, i)] = ref
    for s in full_sizes:
        ref, err = run_case(args.binary, s, 1, None, None, None)
        if err:
            print(f"REF FAIL s={s} full: {err}")
            return 2
        refs[(s, None)] = ref

    def check(label, case, ref):
        nonlocal n_cases, identical, failures
        n_cases += 1
        problems = []
        if case["iter"] != ref["iter"]:
            problems.append(f"iter {case['iter']} != ref {ref['iter']}")
        if ref["energy"] != 0.0:
            rel = abs(case["energy"] - ref["energy"]) / abs(ref["energy"])
        else:
            rel = 0.0
        if rel > ENERGY_TOL:
            problems.append(f"energy rel {rel:.3e} > {ENERGY_TOL:.0e}")
        if case["reldiff"] > RELDIFF_TOL:
            problems.append(f"MaxRelDiff {case['reldiff']:.3e} > {RELDIFF_TOL:.0e}")
        if rel == 0.0 and case["iter"] == ref["iter"]:
            identical += 1
        status = "OK " if not problems else "FAIL"
        bit = "bit-identical" if rel == 0.0 else f"rel={rel:.2e}"
        print(f"[{status}] {label:38s} it={case['iter']:4d} "
              f"E={case['energy']:.6e} MaxRelDiff={case['reldiff']:.2e} {bit}")
        if problems:
            failures.append((label, problems))

    # Capped-iteration matrix
    for s in sizes:
        for r in regions:
            for b in balances:
                for c in costs:
                    for i in iters:
                        label = f"s={s} r={r} b={b} c={c} i={i}"
                        case, err = run_case(args.binary, s, r, b, c, i)
                        if err:
                            failures.append((label, [err]))
                            print(f"[FAIL] {label}: {err}")
                            n_cases += 1
                            continue
                        check(label, case, refs[(s, i)])

    # Natural-completion runs (region independence of total step count)
    for s in full_sizes:
        for r in sorted(set([1] + regions)):
            label = f"s={s} r={r} full"
            case, err = run_case(args.binary, s, r, 1, 1, None)
            if err:
                failures.append((label, [err]))
                print(f"[FAIL] {label}: {err}")
                n_cases += 1
                continue
            check(label, case, refs[(s, None)])

    print("\n================ SUMMARY ================")
    print(f"cases checked        : {n_cases}")
    print(f"bit-identical to ref : {identical}")
    print(f"failures             : {len(failures)}")
    if failures:
        for label, probs in failures:
            print(f"  FAIL {label}: {'; '.join(probs)}")
        return 1
    print("ALL CHECKS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
