#!/usr/bin/env python3
"""Propagate a synthetic fleet catalog over an unsorted request schedule.

Builds a few thousand satellites (LEO, geosynchronous, 12-hour and other
high orbits, with element epochs spread over a month) and asks the
accelerated ``SatrecArray`` for positions at request times that arrive
in no particular order, the way merged ground-station schedules do.
Prints CPU time per propagation and how much memory the call needed on
top of the arrays it returned.

"""
import os
import resource
import sys
import time
from math import pi

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from sgp4.api import Satrec, SatrecArray, WGS72, accelerated

JD2020 = 2458849.5


def build_catalog(n, rng):
    sats = []
    for k in range(n):
        u = rng.random()
        if u < 0.68:
            revs, ecc = rng.uniform(13.0, 15.9), rng.uniform(0, 0.02)
            bstar = rng.uniform(1e-5, 4e-4)
        elif u < 0.80:
            revs, ecc, bstar = rng.uniform(0.98, 1.03), rng.uniform(0, 0.005), 0.0
        elif u < 0.92:
            revs, ecc, bstar = rng.uniform(2.0, 2.01), rng.uniform(0.6, 0.74), 0.0
        else:
            revs, ecc, bstar = rng.uniform(1.6, 2.3), rng.uniform(0, 0.3), 0.0
        s = Satrec()
        s.sgp4init(WGS72, 'i', 20000 + k, 25568.0 + rng.uniform(0, 30),
                   bstar, 0.0, 0.0, ecc, rng.uniform(0, 2 * pi),
                   rng.uniform(0, 1.7), rng.uniform(0, 2 * pi),
                   revs * 2 * pi / 1440.0, rng.uniform(0, 2 * pi))
        sats.append(s)
    return sats


def maxrss():
    m = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    return m if sys.platform == 'darwin' else m * 1024


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 2000
    count = int(sys.argv[2]) if len(sys.argv) > 2 else 600
    rng = np.random.default_rng(2020)
    array = SatrecArray(build_catalog(n, rng))

    t = rng.uniform(JD2020 + 20, JD2020 + 80, count)
    table = np.empty((count, 2))
    table[:, 0] = np.floor(t)
    table[:, 1] = t - table[:, 0]
    jd, fr = table[:, 0], table[:, 1]

    before = maxrss()
    c0 = time.process_time()
    e, r, v = array.sgp4(jd, fr)
    cpu = time.process_time() - c0
    extra = maxrss() - before - (e.nbytes + r.nbytes + v.nbytes)

    print('accelerated:', accelerated)
    print('satellites x times: %d x %d' % (n, count))
    print('error codes:', np.bincount(e.ravel(), minlength=7).tolist())
    print('total cpu: %.3f s  (%.0f ns per propagation)' % (cpu, cpu / e.size * 1e9))
    print('memory beyond returned arrays: %.1f MiB (outputs %.1f MiB)'
          % (max(extra, 0) / 2**20, (e.nbytes + r.nbytes + v.nbytes) / 2**20))


if __name__ == '__main__':
    main()
