"""Probability calibration for binary classifiers. NumPy in, plain Python out."""
from __future__ import annotations
import math
import numpy as np


def brier_score(y_true, y_prob):
    """Mean squared error between predicted probabilities and binary outcomes."""
    return float(np.mean((np.asarray(y_prob, dtype=float) - np.asarray(y_true, dtype=float)) ** 2))


def ece(y_true, y_prob, n_bins=10):
    """Expected Calibration Error: bin-size-weighted mean |confidence - accuracy|.

    Bins span [0, 1] uniformly; empty bins are skipped.
    """
    y_true = np.asarray(y_true, dtype=float)
    y_prob = np.asarray(y_prob, dtype=float)
    total = len(y_true)
    edges = np.linspace(0.0, 1.0, n_bins + 1)
    err = 0.0
    for i in range(n_bins):
        lo, hi = edges[i], edges[i + 1]
        mask = (y_prob >= lo) & (y_prob < hi) if i < n_bins - 1 else (y_prob >= lo) & (y_prob <= hi)
        if not mask.any():
            continue
        conf = float(y_prob[mask].mean())
        acc = float(y_true[mask].mean())
        err += (int(mask.sum()) / total) * abs(conf - acc)
    return float(err)


def platt_scale(y_true, y_score):
    """Fit a Platt sigmoid to raw scores; return a calibrate(scores) callable.

    Applies Platt's correction (smoothed targets t+ and t-) to avoid overfitting
    on the calibration set, then minimises cross-entropy with gradient descent to
    find A, B in  p = 1 / (1 + exp(A * score + B)).

    The returned callable has attributes .A and .B.
    """
    y_true = np.asarray(y_true, dtype=float)
    y_score = np.asarray(y_score, dtype=float)
    n_pos = float(y_true.sum())
    n_neg = float(len(y_true) - n_pos)
    # Platt correction: soften targets to prevent overfitting
    t_pos = (n_pos + 1.0) / (n_pos + 2.0)
    t_neg = 1.0 / (n_neg + 2.0)
    t = np.where(y_true == 1, t_pos, t_neg)
    # Initialise B per Platt 1999; A = 0
    A = 0.0
    B = math.log((n_neg + 1.0) / (n_pos + 1.0)) if n_pos > 0 else 0.0
    lr = 1e-3
    n = float(len(y_true))

    for _ in range(5000):
        fApB = A * y_score + B
        exp_v = np.exp(np.clip(fApB, -500.0, 500.0))
        p = 1.0 / (1.0 + exp_v)
        # grad_{A,B} = -(dL/d{A,B}) / n  (negated to give descent direction)
        # dL/dA = sum((t - p) * score); dL/dB = sum(t - p)
        # so neg-grad = sum((p - t) * score), sum((p - t))
        grad_A = float(np.sum((p - t) * y_score)) / n
        grad_B = float(np.sum(p - t)) / n
        # += because grad_{A,B} is the NEGATED gradient (descent = θ + lr * neg_grad)
        A += lr * grad_A
        B += lr * grad_B

    def calibrate(scores):
        s = np.asarray(scores, dtype=float)
        return 1.0 / (1.0 + np.exp(np.clip(A * s + B, -500.0, 500.0)))

    calibrate.A = A
    calibrate.B = B
    return calibrate


def _pava(values):
    """Pool Adjacent Violators Algorithm — returns isotonic (non-decreasing) fit."""
    # Each block stores [weighted_sum, weight]
    blocks = [[float(v), 1.0] for v in values]
    i = 0
    while i < len(blocks) - 1:
        avg_i = blocks[i][0] / blocks[i][1]
        avg_next = blocks[i + 1][0] / blocks[i + 1][1]
        if avg_i > avg_next:
            blocks[i][0] += blocks[i + 1][0]
            blocks[i][1] += blocks[i + 1][1]
            blocks.pop(i + 1)
            if i > 0:
                i -= 1
        else:
            i += 1
    result = []
    for total, weight in blocks:
        avg = total / weight
        result.extend([avg] * int(round(weight)))
    return np.array(result, dtype=float)


def isotonic_calibrate(y_true, y_score):
    """Fit a non-decreasing step function via PAVA; return a calibrate(scores) callable.

    calibrate(scores) interpolates linearly between fitted knots.
    Requires more calibration data than platt_scale to avoid overfitting.
    """
    y_true = np.asarray(y_true, dtype=float)
    y_score = np.asarray(y_score, dtype=float)
    order = np.argsort(y_score)
    sorted_scores = y_score[order]
    sorted_labels = y_true[order]
    fitted = _pava(sorted_labels)

    def calibrate(scores):
        return np.interp(np.asarray(scores, dtype=float), sorted_scores, fitted)

    calibrate.fitted_scores = sorted_scores
    calibrate.fitted_probs = fitted
    return calibrate


def reliability_diagram(y_true, y_prob, n_bins=10, width=40):
    """ASCII reliability diagram. Returns a multiline string.

    Points on the diagonal (·=model vs *=ideal) indicate good calibration.
    """
    y_true = np.asarray(y_true, dtype=float)
    y_prob = np.asarray(y_prob, dtype=float)
    edges = np.linspace(0.0, 1.0, n_bins + 1)
    bins = []
    for i in range(n_bins):
        lo, hi = edges[i], edges[i + 1]
        mask = (y_prob >= lo) & (y_prob < hi) if i < n_bins - 1 else (y_prob >= lo) & (y_prob <= hi)
        if not mask.any():
            continue
        conf = float(y_prob[mask].mean())
        acc = float(y_true[mask].mean())
        bins.append((conf, acc, int(mask.sum())))

    lines = ["Reliability diagram  (· = model, * = ideal)", ""]
    lines.append(f"{'1.0':>4} |" + "─" * width)
    for row_idx in range(10, -1, -1):
        frac = row_idx / 10.0
        label = f"{frac:.1f} |"
        row = [" "] * width
        ideal_col = min(int(frac * width), width - 1)
        row[ideal_col] = "*"
        for conf, acc, _ in bins:
            if abs(acc - frac) < 0.055:
                col = min(int(conf * width), width - 1)
                row[col] = "·"
        lines.append(label + "".join(row))
    lines.append("      └" + "─" * width)
    lines.append("       0" + " " * (width // 2 - 5) + "confidence" + " " * (width // 2 - 5) + "1")
    return "\n".join(lines)
