#!/usr/bin/env python3
"""Analyze headless libpd captures of the vline~/block~ alignment work.

Each capture lists, per block~ window execution, the host time of local
sample 0, the physical ms per local sample, and the vline~ output vector.
We re-attach every local sample to its host sample index and check:

  A. repeated overlap windows covering the same host sample agree exactly;
  B. every block configuration agrees with the plain (non-overlapped) chain
     at every shared host sample;
  C. the plain chain matches an independent pure-Python reimplementation of
     vline~'s segment semantics, sample by sample;
  D. the graph-rebuild run matches the fixed 4x-overlap run sample for sample
     (surviving ramps and future segments keep host time across rebuilds);
  E. "stop" freezes the envelope and a negative delay jumps immediately.
"""
import os
import sys
import math

RES = os.path.join(os.path.dirname(os.path.abspath(__file__)), "results")
SR = 48000
HOST_MPERS = 1000.0 / SR
TOL = 1e-6


def parse(path):
    msgs = []
    caps = []          # (gen, begin, mpers, n, values)
    sr = None
    with open(path) as f:
        lines = f.read().splitlines()
    i = 0
    while i < len(lines):
        line = lines[i]
        if line.startswith("SR "):
            sr = int(line.split()[1])
        elif line.startswith("MSG "):
            d = {}
            for tok in line.split()[1:]:
                if "=" in tok:
                    k, v = tok.split("=", 1)
                    d[k] = v
            msgs.append(d)
        elif line.startswith("CAP "):
            meta = line.split()
            gen = int(meta[2].split("=")[1])
            begin = float(meta[4].split("=")[1])
            mpers = float(meta[5].split("=")[1])
            n = int(meta[6].split("=")[1])
            vals = [float(x) for x in lines[i + 1][1:].split()]
            assert len(vals) == n
            caps.append((gen, begin, mpers, n, vals))
            i += 2
            continue
        i += 1
    return sr, msgs, caps


def host_map(caps):
    """(half-host-sample slot, DSP generation) -> values emitted there.

    Overlap-only and downsampling windows land on integer host samples;
    upsampling also emits at half-host-sample positions, so half a host
    sample is the finest grid any configuration here can reach.  The
    generation is part of the key because a host sample can be computed by
    windows of successive ticks under different schedules (the boundary
    being the host logical time at which a message was admitted); earlier
    generations keep the schedule in force when they ran.
    """
    m = {}
    for gen, begin, mpers, n, vals in caps:
        for j, v in enumerate(vals):
            t = begin + j * mpers
            slot = int(round(2.0 * t / HOST_MPERS))
            assert abs(t - slot * 0.5 * HOST_MPERS) < 1e-6, (t, slot)
            m.setdefault((slot, gen), []).append(v)
    return m


# -------- independent reference vline~ semantics (host sample grid) -----
class RefSeg:
    def __init__(self, start, stop, target):
        self.start, self.stop, self.target = start, stop, target


def reference(msgs, nsamp):
    """Pure reimplementation: value emitted for host sample index k.

    All events become time-stamped segments on the host axis; "stop" and
    negative-delay jumps are instantaneous segments at the admission time
    (stop first freezes the value then in effect).  The onset rule mirrors
    vline~: sample k reflects the segment state at (k+1) host periods.
    """
    segs = []
    for d in msgs:
        tick = int(d["tick"])
        admit = tick * 64 * HOST_MPERS
        if "stop" in d:
            # the carried value is one host sample ahead of the last emitted
            # sample (vline~ increments after each output), so the freeze
            # value is evaluated one host sample after admission
            frozen = eval_at(segs, 0.0, admit + HOST_MPERS)
            segs = [s for s in segs if s.start < admit]
            segs.append(RefSeg(admit, admit, frozen))
            continue
        value = float(d["value"])
        if d.get("negdelay") == "1":
            segs = [s for s in segs if s.start < admit]
            segs.append(RefSeg(admit, admit, value))
            continue
        dur = float(d["dur"])
        delay = float(d["delay"]) if "delay" in d else 0.0
        start = admit + delay
        segs.append(RefSeg(start, start + dur, value))
    return [eval_at(segs, 0.0, (k + 1) * HOST_MPERS)
            for k in range(nsamp)]


def eval_at(segs, base, t):
    f = base
    target = base
    stoptime = 1e20
    for s in segs:
        if not (s.start < t):
            break
        if stoptime <= s.start:
            f = target
        if s.stop <= s.start:
            f = s.target
        else:
            te = min(t, s.stop)
            slope = (s.target - f) / (s.stop - s.start)
            f = f + slope * (te - s.start)
        target = s.target
        stoptime = s.stop
    if stoptime <= t:
        f = target
    return f


def main():
    failures = []

    def check(name, cond, detail=""):
        status = "PASS" if cond else "FAIL"
        print(f"[{status}] {name}" + (f"  {detail}" if detail else ""))
        if not cond:
            failures.append(name)

    data = {}
    for cfg in ["plain", "identity", "ov2", "ov4", "big", "up2", "down2",
                "ov4_rebuild", "nested"]:
        sr, msgs, caps = parse(os.path.join(RES, cfg + ".txt"))
        assert sr == SR
        data[cfg] = (msgs, caps, host_map(caps))

    # --- A. repeated windows of the SAME generation agree on every sample --
    for cfg in ["ov2", "ov4", "ov4_rebuild", "nested"]:
        hm = data[cfg][2]
        bad = [(k, vs) for k, vs in hm.items() if len(vs) > 1 and
               any(abs(a - b) > TOL for a in vs for b in vs)]
        check(f"A repeated-window consistency [{cfg}]", not bad,
              f"{len(bad)} conflicting (slot,gen)" if bad else
              f"({sum(len(v) - 1 for v in hm.values())} repeated samples)")

    # --- B. every configuration matches plain at the same (slot, gen) ------
    plain = data["plain"][2]
    for cfg in ["identity", "ov2", "ov4", "big", "up2", "down2", "nested"]:
        hm = data[cfg][2]
        common = sorted(set(plain) & set(hm))
        mism = [k for k in common if
                abs(plain[k][0] - hm[k][0]) > TOL]
        check(f"B host-time parity vs plain [{cfg}]", not mism,
              f"{len(common)} shared (slot,gen)" +
              (f", first mismatch {mism[0]}" if mism else ""))

    # --- C. plain chain vs independent Python reference ------------------
    msgs = [m for m in data["plain"][0] if "value" in m or "stop" in m]
    plain_by_slot = {slot: vs[0] for (slot, gen), vs in plain.items()}
    maxhost = max(plain_by_slot) // 2 + 1
    ref = reference(msgs, maxhost)
    cmism = [k for k in range(maxhost)
             if 2 * k in plain_by_slot and
             abs(plain_by_slot[2 * k] - ref[k]) > TOL]
    check("C plain matches independent reference", not cmism,
          f"{len(plain_by_slot)} samples" +
          (f", first mismatch host idx {cmism[0]}" if cmism else ""))

    # --- D. rebuild run matches the fixed overlap run, same generation ----
    fixed = data["ov4"][2]
    rebuilt = data["ov4_rebuild"][2]
    common = sorted(set(fixed) & set(rebuilt))
    dmism = [k for k in common if
             abs(fixed[k][0] - rebuilt[k][0]) > TOL]
    check("D envelope identical across DSP graph rebuild", not dmism,
          f"{len(common)} shared (slot,gen)" +
          (f", first mismatch {dmism[0]}" if dmism else ""))
        # the rebuild run must cover the integer-host-sample timeline with
        # no gaps (half slots are only produced by upsampling configs)
    rslots = sorted(set(slot for (slot, gen) in rebuilt if slot % 2 == 0))
    gaps = [rslots[i] for i in range(1, len(rslots))
            if rslots[i] != rslots[i-1] + 2]
    check("D rebuilt timeline has no host-sample gaps", not gaps,
          f"span {rslots[0]//2}..{rslots[-1]//2}" +
          (f", gap at host {gaps[0]//2}" if gaps else ""))

    # --- E. stop freezes, negative delay jumps immediately ---------------
    allmsgs = data["plain"][0]
    stop_tick = int(next(m["tick"] for m in allmsgs if "stop" in m))
    neg_tick = int(next(m["tick"] for m in allmsgs
                        if m.get("negdelay") == "1"))
    stop_slot0, neg_slot0 = 2 * stop_tick * 64, 2 * neg_tick * 64
    frozen = set(round(plain_by_slot[k], 6)
                 for k in range(stop_slot0, neg_slot0, 2))
    check("E stop freezes the envelope", len(frozen) == 1,
          f"frozen value={next(iter(frozen)) if frozen else None}")
    after_neg = set(round(plain_by_slot[k], 6)
                    for k in range(neg_slot0, neg_slot0 + 128, 2))
    check("E negative delay jumps to new value immediately",
          after_neg == {0.42}, f"values={sorted(after_neg)[:3]}")

    print()
    if failures:
        print(f"{len(failures)} CHECK(S) FAILED: {failures}")
        return 1
    print("ALL CHECKS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
