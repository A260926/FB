"""Peak memory / CPU time of skfmm.distance on a 3-D float32 level set.

Builds a 128^3 single-precision signed field (two overlapping balls),
calls skfmm.distance once and reports CPU time and how much the process
high-water mark grew during the call, compared to the size of the result.
"""
import resource
import sys
import time

import numpy as np
import skfmm

N = 128


def field(n):
    phi = np.empty((n, n, n), dtype=np.float32)
    g = np.linspace(-1.0, 1.0, n)
    for k in range(n):
        a = np.sqrt((g[k] + 0.2) ** 2 + g[:, None] ** 2 + g[None, :] ** 2) - 0.45
        b = np.sqrt((g[k] - 0.3) ** 2 + (g[:, None] - 0.1) ** 2 + g[None, :] ** 2) - 0.3
        phi[k] = np.minimum(a, b)
    return phi


def hwm_bytes():
    r = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    return r if sys.platform == "darwin" else r * 1024


phi = field(N)
dx = 2.0 / (N - 1)
before = hwm_bytes()
t0 = time.process_time()
d = skfmm.distance(phi, dx=dx)
cpu = time.process_time() - t0
grow = hwm_bytes() - before
res = np.asarray(d).nbytes
print("volume %dx%dx%d %s -> distance: cpu %.2f s, peak RSS +%.1f MiB "
      "(result %.1f MiB, %.1fx)" % (N, N, N, phi.dtype, cpu, grow / 2**20,
                                    res / 2**20, grow / res))
