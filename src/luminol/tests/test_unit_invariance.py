#!/usr/bin/env python
# coding=utf-8
"""
Regression tests for unit / axis invariance of luminol.

The same underlying monitoring curve must produce identical anomaly windows
and scores when only the value unit changes (ms<->s/us, bytes<->MB,
tenths-of-degree<->C/K/F, percent<->ratio, reference-baseline subtraction)
or when the time axis is re-based (e.g. post-mortem timeline starting at the
accident origin).  Correlation coefficients and shifts must likewise be
invariant to affine transformations of either series.
"""
import os
import random
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))

from luminol.anomaly_detector import AnomalyDetector
from luminol.correlator import Correlator
from luminol.modules.time_series import TimeSeries
from luminol.algorithms.anomaly_detector_algorithms import AnomalyDetectorAlgorithm

T0 = 1700000000
N = 2400


def latency_ms(seed, n=N):
    rng = random.Random(seed)
    level = rng.randint(40, 160)
    out = []
    for i in range(n):
        v = level + rng.randint(-8, 8)
        if 1100 < i < 1116:
            v += rng.randint(10, 40)
        out.append(max(v, 0))
    return out


def temperature_tenths(seed, n=N):
    rng = random.Random(seed)
    level = rng.randint(150, 350)
    out = []
    for i in range(n):
        v = level + rng.randint(-25, 25)
        if 1100 < i < 1116:
            v += rng.randint(10, 40)
        out.append(v)
    return out


def index_windows(detector):
    """Return windows as (start_index, end_index, exact_index, score)."""
    timestamps = detector.time_series.timestamps
    position = {ts: i for i, ts in enumerate(timestamps)}
    return [(position[a.start_timestamp], position[a.end_timestamp],
             position[a.exact_timestamp], a.anomaly_score)
            for a in detector.get_anomalies()]


def detect(values, factor=1.0, offset=0.0, dt=0):
    series = {T0 + dt + i: v * factor + offset for i, v in enumerate(values)}
    detector = AnomalyDetector(series)
    return index_windows(detector), list(detector.get_all_scores().values)


class TestUnitInvariance(unittest.TestCase):

    def assertSameDetection(self, base_values, transform):
        factor, offset, dt, label = transform
        base_windows, base_scores = detect(base_values)
        got_windows, got_scores = detect(base_values, factor, offset, dt)
        self.assertEqual(got_windows, base_windows,
                         msg='windows differ for transform %s' % label)
        self.assertEqual(got_scores, base_scores,
                         msg='scores differ for transform %s' % label)

    def test_latency_units(self):
        for seed in (7, 32, 44):
            values = latency_ms(seed)
            for transform in ((0.001, 0.0, 0, 's'),
                              (1000.0, 0.0, 0, 'us'),
                              (1.0, -100.0, 0, 'subtract-reference'),
                              (0.001, 0.0, -T0, 'seconds-axis-zero')):
                self.assertSameDetection(values, transform)

    def test_temperature_units(self):
        for seed in (6, 23, 41):
            values = temperature_tenths(seed)
            # Base representation is degrees Celsius (tenths * 0.1).
            base_windows, base_scores = detect(values, 0.1, 0.0)
            for factor, offset, label in ((0.1, 273.15, 'Kelvin'),
                                           (0.18, 32.0, 'Fahrenheit'),
                                           (0.1, -20.0, 'baseline-shift'),
                                           (0.1, 273.15, 'Kelvin-rebased-axis')):
                dt = -T0 if 'rebased' in label else 0
                got_windows, got_scores = detect(values, factor, offset, dt)
                self.assertEqual(got_windows, base_windows,
                                 msg='windows differ for %s seed %d' % (label, seed))
                self.assertEqual(got_scores, base_scores,
                                 msg='scores differ for %s seed %d' % (label, seed))

    def test_time_axis_rebase_at_origin(self):
        """A window starting at timestamp 0 must not be dropped or shifted."""

        class BoundaryScores(AnomalyDetectorAlgorithm):
            def __init__(self, time_series, baseline_time_series=None):
                super(BoundaryScores, self).__init__(
                    self.__class__.__name__, time_series, baseline_time_series)

            def _set_scores(self):
                scores = {}
                for i, timestamp in enumerate(self.time_series.timestamps):
                    # First three points are above the explicit threshold 5.
                    scores[timestamp] = 10.0 if i < 3 else 0.0
                self.anom_scores = TimeSeries(scores)

        for timestamps in (list(range(10)), [T0 + i for i in range(10)]):
            series = {ts: 1.0 for ts in timestamps}
            detector = AnomalyDetector(series, score_threshold=5,
                                       algorithm_class=BoundaryScores)
            windows = detector.get_anomalies()
            self.assertEqual(len(windows), 1)
            anomaly = windows[0]
            self.assertEqual(anomaly.start_timestamp, timestamps[0])
            self.assertEqual(anomaly.end_timestamp, timestamps[2])
            self.assertEqual(anomaly.exact_timestamp, timestamps[0])


class TestCorrelatorInvariance(unittest.TestCase):

    def setUp(self):
        rng = random.Random(5)
        self.load = []
        self.latency = []
        for i in range(600):
            burst = 30 if 250 < i < 270 else 0
            self.load.append(200 + (i % 13) + burst + rng.randint(-3, 3))
            self.latency.append(40 + 2 * (i % 13) + 2 * burst + rng.randint(-2, 2))
        self.a = {T0 + i: v for i, v in enumerate(self.load)}
        self.b = {T0 + i: v for i, v in enumerate(self.latency)}

    def correlate_transformed(self, fa=1.0, oa=0.0, fb=1.0, ob=0.0, dt=0):
        a = {T0 + dt + i: v * fa + oa for i, v in enumerate(self.load)}
        b = {T0 + dt + i: v * fb + ob for i, v in enumerate(self.latency)}
        result = Correlator(a, b).get_correlation_result()
        return result.coefficient, result.shift

    def test_load_latency_correlation_is_high(self):
        coefficient, shift = self.correlate_transformed()
        self.assertAlmostEqual(coefficient, 0.948613, places=5)
        self.assertEqual(shift, 0)

    def test_headroom_translation_matches_load(self):
        # headroom = load - capacity: a pure translation that happens to make
        # every value negative (oversold).  Pearson correlation is translation
        # invariant, so it must match the load pairing exactly.
        headroom = {T0 + i: v - 1000 for i, v in enumerate(self.load)}
        load_result = Correlator(self.a, self.b).get_correlation_result()
        headroom_result = Correlator(headroom, self.b).get_correlation_result()
        self.assertAlmostEqual(headroom_result.coefficient,
                               load_result.coefficient, delta=1e-9)
        self.assertEqual(headroom_result.shift, load_result.shift)
        self.assertAlmostEqual(headroom_result.coefficient, 0.948613, places=5)

    def test_affine_and_axis_transforms_invariant(self):
        base_coeff, base_shift = self.correlate_transformed()
        for kwargs in ({'fa': 0.001}, {'fa': 1000.0}, {'fa': 1e-6},
                       {'oa': 273.15}, {'fa': 0.1, 'oa': 273.15},
                       {'fb': 0.01}, {'ob': -40.0}, {'fa': 0.001, 'fb': 0.01},
                       {'dt': -T0}, {'dt': -(T0 + 250)},
                       {'oa': -1000.0, 'dt': -T0}):
            coeff, shift = self.correlate_transformed(**kwargs)
            self.assertAlmostEqual(coeff, base_coeff, delta=1e-9,
                                   msg='coefficient changed for %r' % kwargs)
            self.assertEqual(shift, base_shift, msg='shift changed for %r' % kwargs)


if __name__ == '__main__':
    unittest.main()
