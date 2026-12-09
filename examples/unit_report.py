#!/usr/bin/env python3
"""Run luminol on the same metrics exported in different units.

Usage: python3 examples/unit_report.py [--long N]

The dashboard pipeline stores some metrics in base units and others in
display units (ms vs s, percent vs ratio, Celsius vs Kelvin, headroom
relative to a capacity line).  This script runs the anomaly detector and
the correlator on each pair of exports and prints what comes out, plus the
peak Python heap used by the detector on a long series.
"""
import os
import random
import sys
import time
import tracemalloc

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src'))

from luminol.anomaly_detector import AnomalyDetector  # noqa: E402
from luminol.correlator import Correlator  # noqa: E402

T0 = 1700000000


def latency_ms(seed, n=2400):
    rng = random.Random(seed)
    level = rng.randint(40, 160)
    out = []
    for i in range(n):
        v = level + rng.randint(-8, 8)
        if 1100 < i < 1116:
            v += rng.randint(10, 40)
        out.append(max(v, 0))
    return out


def temperature_tenths(seed, n=2400):
    rng = random.Random(seed)
    level = rng.randint(150, 350)
    out = []
    for i in range(n):
        v = level + rng.randint(-25, 25)
        if 1100 < i < 1116:
            v += rng.randint(10, 40)
        out.append(v)
    return out


def anomalies(values, factor=1.0, offset=0.0):
    series = {T0 + i: v * factor + offset for i, v in enumerate(values)}
    det = AnomalyDetector(series)
    return [(a.start_timestamp - T0, a.end_timestamp - T0, a.exact_timestamp - T0) for a in det.get_anomalies()]


def compare(name, values, base_unit, variants):
    base = anomalies(values, *base_unit[1:])
    parts = []
    for label, factor, offset in variants:
        got = anomalies(values, factor, offset)
        moved = len(set(got) ^ set(base))
        parts.append('%s:%s' % (label, 'same' if got == base else '%d windows differ' % moved))
    print('%-14s %-3s windows=%-3d  %s' % (name, base_unit[0], len(base), '  '.join(parts)))


def show_detector():
    print('== anomaly windows, same data in other units ==')
    for seed in (7, 32, 44):
        compare('latency#%d' % seed, latency_ms(seed), ('ms', 1.0, 0.0),
                (('s', 0.001, 0.0), ('us', 1000.0, 0.0)))
    for seed in (6, 23, 41):
        compare('disk_temp#%d' % seed, temperature_tenths(seed), ('C', 0.1, 0.0),
                (('K', 0.1, 273.15), ('F', 0.18, 32.0)))


def show_correlator():
    print('== correlation coefficient ==')
    rng = random.Random(5)
    load = []
    lat = []
    for i in range(600):
        burst = 30 if 250 < i < 270 else 0
        load.append(200 + (i % 13) + burst + rng.randint(-3, 3))
        lat.append(40 + 2 * (i % 13) + 2 * burst + rng.randint(-2, 2))
    a = {T0 + i: v for i, v in enumerate(load)}
    b = {T0 + i: v for i, v in enumerate(lat)}
    headroom = {T0 + i: v - 1000 for i, v in enumerate(load)}
    print('load     vs latency : %.6f' % Correlator(a, b).get_correlation_result().coefficient)
    print('headroom vs latency : %.6f' % Correlator(headroom, b).get_correlation_result().coefficient)


def show_memory(n):
    print('== detector heap on a long series ==')
    rng = random.Random(99)
    series = {T0 + i: 100 + rng.randint(-10, 10) + (60 if i % 5000 == 2500 else 0) for i in range(n)}
    tracemalloc.start()
    start = time.time()
    AnomalyDetector(series)
    peak = tracemalloc.get_traced_memory()[1]
    tracemalloc.stop()
    print('samples=%d peak_heap=%.1f MiB elapsed=%.1fs' % (n, peak / 2.0 ** 20, time.time() - start))


if __name__ == '__main__':
    n = 20000
    if '--long' in sys.argv:
        n = int(sys.argv[sys.argv.index('--long') + 1])
    show_detector()
    show_correlator()
    show_memory(n)
