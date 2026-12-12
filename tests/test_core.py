import numpy as np
from calibrateml import brier_score, ece, platt_scale, isotonic_calibrate, reliability_diagram


def test_brier_perfect():
    assert brier_score([1, 0, 1, 0], [1.0, 0.0, 1.0, 0.0]) == 0.0


def test_brier_worst():
    assert brier_score([1, 0], [0.0, 1.0]) == 1.0


def test_ece_well_calibrated():
    y_true = [1] * 50 + [0] * 50
    y_prob = [0.95] * 50 + [0.05] * 50
    assert ece(y_true, y_prob) < 0.1


def test_ece_miscalibrated():
    # All predictions say 0.9 but only half are positive
    y_true = [1, 0] * 20
    y_prob = [0.9] * 40
    assert ece(y_true, y_prob) > 0.3


def test_platt_scale_monotone():
    rng = np.random.default_rng(42)
    scores = rng.random(200)
    labels = (scores + rng.normal(0, 0.2, 200) > 0.5).astype(float)
    cal = platt_scale(labels, scores)
    s = np.linspace(0.0, 1.0, 50)
    probs = cal(s)
    assert all(probs[i] <= probs[i + 1] + 1e-9 for i in range(len(probs) - 1))


def test_platt_scale_range():
    scores = [0.1, 0.4, 0.6, 0.9]
    labels = [0, 0, 1, 1]
    cal = platt_scale(labels, scores)
    probs = cal(scores)
    assert all(0.0 <= float(p) <= 1.0 for p in probs)


def test_platt_attributes():
    cal = platt_scale([0, 1], [0.3, 0.7])
    assert hasattr(cal, "A") and hasattr(cal, "B")


def test_isotonic_non_decreasing():
    scores = [0.1, 0.3, 0.6, 0.8]
    labels = [0, 0, 1, 1]
    cal = isotonic_calibrate(labels, scores)
    probs = cal(scores)
    assert all(probs[i] <= probs[i + 1] + 1e-9 for i in range(len(probs) - 1))


def test_isotonic_range():
    rng = np.random.default_rng(7)
    scores = rng.random(100)
    labels = (scores > 0.5).astype(float)
    cal = isotonic_calibrate(labels, scores)
    probs = cal(np.linspace(0.0, 1.0, 20))
    assert all(0.0 <= float(p) <= 1.0 for p in probs)


def test_reliability_diagram_returns_string():
    y_true = [1, 0, 1, 0] * 5
    y_prob = [0.8, 0.2, 0.7, 0.3] * 5
    diag = reliability_diagram(y_true, y_prob)
    assert isinstance(diag, str)
    assert "Reliability" in diag
    assert "*" in diag
