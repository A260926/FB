#!/usr/bin/env python3
"""Analyze task_verify tap dumps: align chain B (block~/overlap/resample
vline~) window vectors to the host sample grid and compare against chain A
(the ordinary top-level vline~, the independent time reference).

Usage: analyze.py <prefix> [--json out.json]

<prefix> is the probe output prefix, e.g. task_verify/out/before/ovl1024_o4
It reads <prefix>_taps.csv and <prefix>_dac.csv.
"""
import json
import math
import sys

SR_HOST = 48000.0
DT_HOST_MS = 1000.0 / SR_HOST          # 0.0208333 ms per host sample
T_TICK_MS = 64 * DT_HOST_MS            # 1.333333 ms per libpd process tick


def parse_taps(path):
    recs = []
    with open(path) as f:
        lines = f.read().splitlines()
    i = 0
    while i < len(lines):
        ln = lines[i]
        if ln.startswith("REC "):
            p = ln.split()
            r = dict(
                id=int(p[1]), serial=int(p[2]), phase=int(p[3]), n=int(p[4]),
                sr=float(p[5]), overlap=int(p[6]), host_ms=float(p[7]),
                map_dt=float(p[8]), map_origin=float(p[9]), map_valid=int(p[10]),
            )
            i += 1
            if i < len(lines) and not lines[i].startswith("REC ") and lines[i].strip():
                r["data"] = [float(x) for x in lines[i].split()]
            else:
                r["data"] = []
            recs.append(r)
        i += 1
    return recs


def parse_dac(path):
    ticks = {}
    try:
        with open(path) as f:
            for ln in f:
                if ln.startswith("#") or not ln.strip():
                    continue
                p = ln.split()
                k = int(p[0])
                ticks[k] = [float(x) for x in p[1:65]]
    except FileNotFoundError:
        pass
    return ticks


def build_reference(recs):
    """Chain A (tap id 1, or the identity n==64/48k records): host sample -> value."""
    ref = {}
    id1 = [r for r in recs if r.get("id") == 1]
    if id1:
        a_recs = id1
    else:
        a_recs = [r for r in recs if r["n"] == 64 and abs(r["sr"] - SR_HOST) < 1]
    for r in a_recs:
        k = round(r["host_ms"] / T_TICK_MS) - 1
        for j, v in enumerate(r["data"]):
            ref[k * 64 + j] = v
    return ref, a_recs


def interp_ref(ref, hs):
    """Linear interpolation of chain A at fractional host sample hs."""
    i = math.floor(hs)
    f = hs - i
    v0 = ref.get(i)
    v1 = ref.get(i + 1)
    if v0 is None and v1 is None:
        return None
    if v0 is None:
        return v1
    if v1 is None:
        return v0
    return v0 + (v1 - v0) * f


def b_mapping(r):
    """Return (h0_host_sample, spacing_host_samples_per_local) for record r.

    For patched builds the tap records the core-published map in ms; use it
    when valid.  Otherwise derive the canonical alignment: the record ran on
    host tick k (from host clock) whose block starts at host sample k*64;
    the true local sample spacing removes the overlap multiplicity from the
    context sample rate (overlap adds window executions, not sample rate).
    """
    if r.get("map_valid"):
        h0 = r["map_origin"] / DT_HOST_MS
        spacing = r["map_dt"] / DT_HOST_MS
        return h0, spacing
    k = round(r["host_ms"] / T_TICK_MS) - 1
    h0 = k * 64.0
    true_sr = r["sr"] / max(1, r["overlap"])
    spacing = SR_HOST / true_sr
    return h0, spacing


def analyze(prefix):
    recs = parse_taps(prefix + "_taps.csv")
    dac = parse_dac(prefix + "_dac.csv")
    ref, a_recs = build_reference(recs)

    # cross-check tap A vs dac channel 0
    dac_err = 0.0
    dac_n = 0
    for r in a_recs:
        k = round(r["host_ms"] / T_TICK_MS) - 1
        d = dac.get(k)
        if d:
            for j, v in enumerate(r["data"]):
                dac_err = max(dac_err, abs(v - d[j]))
                dac_n += 1

    b_recs = [r for r in recs if r["id"] == 2 or (r["n"] != 64)]
    # id is unreliable in old dumps; prefer n != 64 for chain B
    b_recs = [r for r in recs if r["n"] != 64]

    results = []
    # grid: host sample -> list of (record serial/phase, value) from B
    coverage = {}
    max_vs_ref = 0.0
    max_vs_ref_key = None
    n_cmp = 0
    n_outrange = 0
    for r in b_recs:
        h0, spacing = b_mapping(r)
        mapped = []
        for j, v in enumerate(r["data"]):
            hs = h0 + j * spacing
            mapped.append((hs, v))
            hs_int = int(round(hs))
            coverage.setdefault(hs_int, []).append((r["phase"], r["serial"], j, v))
            rv = interp_ref(ref, hs)
            if rv is None:
                n_outrange += 1
                continue
            err = abs(v - rv)
            if err > max_vs_ref:
                max_vs_ref = err
                max_vs_ref_key = (r["phase"], r["serial"], j, hs, v, rv)
            n_cmp += 1
        results.append(dict(phase=r["phase"], serial=r["serial"], n=r["n"],
                             sr=r["sr"], overlap=r["overlap"],
                             host_ms=r["host_ms"], h0=h0, spacing=spacing,
                             nsamp=len(r["data"])))

    # repeated-coverage pairwise disagreement (same host sample, >=2 B vals)
    max_rep_disagree = 0.0
    rep_worst = None
    n_rep_points = 0
    n_rep_pairs = 0
    for hs, lst in coverage.items():
        if len(lst) >= 2:
            n_rep_points += 1
            vals = [x[3] for x in lst]
            lo, hi = min(vals), max(vals)
            if hi - lo > max_rep_disagree:
                max_rep_disagree = hi - lo
                rep_worst = (hs, lst)
            for a in range(len(vals)):
                for b in range(a + 1, len(vals)):
                    n_rep_pairs += 1

    # edge placement: find largest jump in A reference and in each B mapped
    # series around the scripted jump times; report transition host samples.
    def edges_from_series(points):
        pts = sorted(points)
        edges = []
        for (h1, v1), (h2, v2) in zip(pts, pts[1:]):
            if abs(v2 - v1) > 0.05:
                edges.append((h2, v2 - v1))
        return edges

    a_edges = []
    for hs in sorted(ref):
        if hs + 1 in ref and abs(ref[hs + 1] - ref[hs]) > 0.05:
            a_edges.append((hs + 1, ref[hs + 1] - ref[hs]))

    b_edge_summary = []
    for r in b_recs:
        h0, spacing = b_mapping(r)
        pts = [(h0 + j * spacing, v) for j, v in enumerate(r["data"])]
        e = edges_from_series(pts)
        if e:
            b_edge_summary.append(dict(phase=r["phase"], serial=r["serial"],
                                       edges=[(round(h, 2), round(dv, 4)) for h, dv in e]))

    summary = dict(
        prefix=prefix,
        n_records=len(recs),
        n_a=len(a_recs),
        n_b=len(b_recs),
        ref_host_samples=len(ref),
        tapA_vs_dac_maxerr=dac_err,
        tapA_vs_dac_samples=dac_n,
        b_samples_compared=n_cmp,
        b_samples_outside_ref=n_outrange,
        max_B_vs_A_err=max_vs_ref,
        max_B_vs_A_at=max_vs_ref_key,
        repeated_host_points=n_rep_points,
        repeated_pairs=n_rep_pairs,
        max_repeated_disagreement=max_rep_disagree,
        repeated_worst=rep_worst,
        a_edges=a_edges[:40],
        b_edges=b_edge_summary[:60],
        b_windows=results,
    )
    return summary


def main():
    prefix = sys.argv[1]
    outjson = None
    if "--json" in sys.argv:
        outjson = sys.argv[sys.argv.index("--json") + 1]
    s = analyze(prefix)
    print(f"== {prefix}")
    print(f"records={s['n_records']} A={s['n_a']} B={s['n_b']} "
          f"ref samples={s['ref_host_samples']}")
    print(f"tapA vs dac ch0 max err = {s['tapA_vs_dac_maxerr']:.3e} "
          f"over {s['tapA_vs_dac_samples']} samples")
    print(f"B vs A: compared={s['b_samples_compared']} "
          f"outside_ref={s['b_samples_outside_ref']} "
          f"MAX abs err = {s['max_B_vs_A_err']:.6g}")
    if s["max_B_vs_A_at"]:
        print("  worst at (phase,ser,j,hs,B,A):",
              tuple(round(x, 4) if isinstance(x, float) else x
                    for x in s["max_B_vs_A_at"]))
    print(f"repeated coverage: host points with >=2 windows={s['repeated_host_points']} "
          f"pairs={s['repeated_pairs']} max intra-host disagreement="
          f"{s['max_repeated_disagreement']:.6g}")
    if s["repeated_worst"]:
        hs, lst = s["repeated_worst"]
        print("  worst repeat host sample", hs, "records:",
              [(p, se, j, round(v, 5)) for p, se, j, v in lst])
    print("A edges (host sample, delta):", s["a_edges"][:20])
    print("B edges per window (first 12):")
    for w in s["b_edges"][:12]:
        print("  ", w)
    if outjson:
        with open(outjson, "w") as f:
            json.dump(s, f, indent=1, default=str)
        print("wrote", outjson)


if __name__ == "__main__":
    main()
