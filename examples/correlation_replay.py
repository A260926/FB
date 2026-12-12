import tracemalloc

import numpy as np
import pyfar as pf

a = np.array([.5, -.5, .25, -.125, .625])
b = np.array([.25, .6, -.3, 0, .25])
fs = 24000
normal = pf.dsp.correlate(pf.Signal(a, fs), pf.Signal(b, fs), "cyclic", True)
for name, exponents in (("same_loud", (510, 510)), ("opposite_gains", (620, -610))):
    left = pf.Signal(np.ldexp(a, exponents[0]), fs)
    right = pf.Signal(np.ldexp(b, exponents[1]), fs)
    with np.errstate(all="ignore"):
        measured = pf.dsp.correlate(left, right, "cyclic", True)
    delta = float(np.max(np.abs(measured.time - normal.time)))
    print(f"{name}_finite={np.isfinite(measured.time).all()} delta={delta:.9g}")

rng = np.random.default_rng(19)
size = 57
left = pf.Signal(rng.uniform(-1, 1, (12, 1, size)), fs)
right = pf.Signal(rng.uniform(-1, 1, (1, 14, size)), fs)
tracemalloc.start()
result = pf.dsp.correlate(left, right, "cyclic", True)
_, peak = tracemalloc.get_traced_memory()
tracemalloc.stop()
print(f"broadcast_extra_bytes={peak - result.time.nbytes - result.times.nbytes}")
