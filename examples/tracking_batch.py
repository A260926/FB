"""Batch time-scale and pointing conversions for a tracking pass.

Run from the repository root after building the extension in place::

    python examples/tracking_batch.py

Prints a few TAI-UTC samples around the mid-2012 leap second, round-trip residuals
for the UTC<->TAI and observed<->ICRS conversions, and CPU time per
million elements for each stage.
"""
import os
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import erfa  # noqa: E402

N = 400_000
rng = np.random.default_rng(20161231)


def cpu(func, *args):
    t0 = time.process_time()
    out = func(*args)
    return time.process_time() - t0, out


# --- Time stamps: one pass across the 2012-06-30 leap second plus a
# --- scattered archive spanning 1972-2026 (UTC quasi-JD, two-part).
mjd = rng.integers(41317, 61400, N).astype(float)
utc1 = np.full(N, 2400000.5) + mjd
utc2 = rng.uniform(0.0, 1.0, N)

dt, (tai1, tai2) = cpu(erfa.utctai, utc1, utc2)
print(f"utctai   {dt / N * 1e6 * 1e3:9.1f} ms per 1e6")
dt, (back1, back2) = cpu(erfa.taiutc, tai1, tai2)
print(f"taiutc   {dt / N * 1e6 * 1e3:9.1f} ms per 1e6")
res = np.abs((back1 - utc1) + (back2 - utc2)) * 86400.0
print(f"UTC->TAI->UTC max residual {res.max():.3e} s")

print("TAI-UTC samples:")
for (iy, im, id_, ih, imin, sec) in [(2012, 6, 29, 12, 0, 0.0),
                                     (2012, 6, 30, 12, 0, 0.0),
                                     (2012, 6, 30, 23, 59, 59.5),
                                     (2012, 6, 30, 23, 59, 60.5),
                                     (2012, 7, 1, 0, 0, 0.5),
                                     (2012, 7, 1, 12, 0, 0.0)]:
    u1, u2 = erfa.dtf2d("UTC", iy, im, id_, ih, imin, sec)
    t1, t2 = erfa.utctai(u1, u2)
    f1, f2 = erfa.cal2jd(iy, im, id_)
    f2 = f2 + (3600.0 * ih + 60.0 * imin + sec) / 86400.0
    print(f"  {iy:04d}-{im:02d}-{id_:02d} {ih:02d}:{imin:02d}:{sec:04.1f} UTC"
          f"  TAI-UTC = {((t1 - f1) + (t2 - f2)) * 86400.0:8.3f} s")

# --- Pointing: observed Az/ZD from the mount encoders back to ICRS.
astrom, eo = erfa.apco13(2457760.5, 0.75, 0.3, -2.70, 0.35, 2000.0,
                         0.0, 0.0, 800.0, 5.0, 0.3, 0.55)
az = rng.uniform(0.0, 2 * np.pi, N)
zd = np.arccos(rng.uniform(np.cos(np.radians(85.0)), 1.0, N))

dt_o, (ri, di) = cpu(erfa.atoiq, "A", az, zd, astrom)
dt_i, (rc, dc) = cpu(erfa.aticq, ri, di, astrom)
print(f"atoiq    {dt_o / N * 1e6 * 1e3:9.1f} ms per 1e6")
print(f"aticq    {dt_i / N * 1e6 * 1e3:9.1f} ms per 1e6")

ri2, di2 = erfa.atciq(rc, dc, 0.0, 0.0, 0.0, 0.0, astrom)
aob, zob, hob, dob, rob = erfa.atioq(ri2, di2, astrom)
sep = erfa.seps(az, np.pi / 2 - zd, aob, np.pi / 2 - zob)
print(f"observed->ICRS->observed max residual {np.degrees(sep.max()) * 3.6e6:.4f} mas")
