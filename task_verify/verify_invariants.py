#!/usr/bin/env python3
"""Epoch-aware invariant checks for the vline~ host-time fix.

The raw comparison in analyze.py mixes windows computed before a message
boundary with windows computed after it; the task's boundary semantics
explicitly allow already-computed windows to keep the old schedule.  This
checker measures the two invariants that must hold after the fix:

  I1 (same-tick mapping): for every chain-B window record, the samples that
     map onto the executing host tick's own 64-sample block are compared
     with chain A's record for that same tick (same messages accepted).
  I2 (same-epoch repeated coverage): host samples covered by >=2 chain-B
     windows whose executions lie in the same schedule epoch (no logged
     envelope/stop/negative event boundary between them) must carry equal
     values.

It also reports boundary edge placement for the scripted jumps.

Usage: verify_invariants.py <prefix> [--threshold 1e-4]
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from analyze import parse_taps, parse_dac, build_reference, interp_ref, T_TICK_MS, DT_HOST_MS


def parse_events(path):
    ev = []
    try:
        with open(path) as f:
            for ln in f:
                if ln.startswith("#") or not ln.strip():
                    continue
                p = ln.split()
                ev.append(dict(tick=int(p[0]), action=p[1],
                               a=float(p[2]), b=float(p[3]), c=float(p[4])))
    except FileNotFoundError:
        pass
    return ev


def record_tick(r):
    if r.get("map_valid"):
        return int(round((r["map_origin"] / DT_HOST_MS) / 64.0))
    return int(round(r["host_ms"] / T_TICK_MS)) - 1


def mapping(r):
    if r.get("map_valid"):
        h0 = r["map_origin"] / DT_HOST_MS
        spacing = r["map_dt"] / DT_HOST_MS
        return h0, spacing
    k = record_tick(r)
    return k * 64.0, SR_SPACING(r)


def SR_SPACING(r):
    return 48000.0 / max(1, r["sr"] / max(1, r["overlap"]))


def event_boundary_ticks(events):
    """Ticks at which the accepted schedule changes."""
    return sorted({e["tick"] for e in events
                   if e["action"] in ("env", "stop", "negjump", "blockset")})


def same_epoch(k1, k2, bounds):
    lo, hi = sorted((k1, k2))
    return not any(lo < b <= hi for b in bounds)


def main():
    prefix = sys.argv[1]
    thr = 1e-4
    if "--threshold" in sys.argv:
        thr = float(sys.argv[sys.argv.index("--threshold") + 1])

    recs = parse_taps(prefix + "_taps.csv")
    events = parse_events(prefix + "_events.csv")
    ref, a_recs = build_reference(recs)
    bounds = event_boundary_ticks(events)

    b_recs = [r for r in recs if r.get("id") == 2]
    if not b_recs:  # old dumps where tap symbol args parsed as id 0
        b_recs = [r for r in recs if r["n"] != 64]

    # ---- I1: same-tick tag-aligned comparison -------------------------
    # Chain A output sample at absolute index hsA is evaluated at tag
    # (hsA+1) host samples; chain B sample j of a record whose sample-0
    # instant is at h0 and whose local spacing is `spacing` host samples is
    # evaluated at tag h0 + (j+1)*spacing.  Equating tags gives the A index
    # hsA = h0 + (j+1)*spacing - 1.  Keep only tags belonging to this execution
    # tick's own 64-sample block.
    i1_max = 0.0
    i1_n = 0
    i1_worst = None
    for r in b_recs:
        k = record_tick(r)
        h0, spacing = mapping(r)
        tag_lo = k * 64.0 + 1.0 - 1e-6   # A tick k tags: k*64+i+1
        tag_hi = (k + 1) * 64.0 + 1e-6
        for j, v in enumerate(r["data"]):
            q = h0 + (j + 1) * spacing   # shared sample-tag coordinate
            if q < tag_lo or q > tag_hi:
                continue
            hs_a = q - 1.0               # A absolute index with tag q
            rv = interp_ref(ref, hs_a)
            if rv is None:
                continue
            err = abs(v - rv)
            i1_n += 1
            if err > i1_max:
                i1_max = err
                i1_worst = (r["phase"], r["serial"], k, j, round(hs_a, 3),
                            round(v, 6), round(rv, 6))

    # ---- I2: same-epoch repeated coverage (keyed by tag coordinate) ----
    grid = {}
    for r in b_recs:
        k = record_tick(r)
        h0, spacing = mapping(r)
        for j, v in enumerate(r["data"]):
            q = h0 + (j + 1) * spacing   # shared sample-tag coordinate
            key = round(q * 4) / 4.0   # quarter-host-sample bucket
            grid.setdefault(key, []).append((r, k, v))

    i2_max = 0.0
    i2_worst = None
    i2_pairs = 0
    i2_points = 0
    for hs, lst in grid.items():
        if len(lst) < 2:
            continue
        for a in range(len(lst)):
            for b in range(a + 1, len(lst)):
                r1, k1, v1 = lst[a]
                r2, k2, v2 = lst[b]
                if r1["phase"] != r2["phase"]:
                    continue
                if not same_epoch(k1, k2, bounds):
                    continue
                i2_pairs += 1
                d = abs(v1 - v2)
                if d > i2_max:
                    i2_max = d
                    i2_worst = (hs, [(r["phase"], r["serial"], k, round(v, 6))
                                     for r, k, v in lst])
        if len(lst) >= 2:
            i2_points += 1

    # ---- boundary edge placement vs A --------------------------------
    a_edges = []
    for hs in sorted(ref):
        if hs + 1 in ref and abs(ref[hs + 1] - ref[hs]) > 0.05:
            a_edges.append((hs + 1, ref[hs + 1] - ref[hs]))

    print(f"== invariants {prefix}")
    print(f"events: {[(e['tick'], e['action']) for e in events][:30]}")
    print(f"boundary ticks: {bounds}")
    print(f"I1 same-tick B-vs-A: samples={i1_n} MAX err={i1_max:.3e} "
          f"({'PASS' if i1_max < thr else 'FAIL'} thr={thr:g})")
    if i1_worst:
        print("   worst (phase,ser,tick,j,hs,B,A):", i1_worst)
    print(f"I2 same-epoch overlap: pairs={i2_pairs} gridpoints={i2_points} "
          f"MAX disagreement={i2_max:.3e} "
          f"({'PASS' if i2_max < thr else 'FAIL'} thr={thr:g})")
    if i2_worst:
        print("   worst at hs", i2_worst[0], "records:", i2_worst[1])
    print("A edges:", a_edges[:20])

    ok = i1_max < thr and i2_max < thr
    print("OVERALL:", "PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
