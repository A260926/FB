# -*- coding: utf-8 -*-
"""
   trueskill.truncation
   ~~~~~~~~~~~~~~~~~~~~

   Numerically stable evaluation of the truncation-factor statistics (the
   "V" and "W" functions) used by the TrueSkill factor graph.

   The textbook formulas ``V = phi(x) / Phi(x)`` and ``W = V * (V + x)``
   become unusable in double precision when ``x`` is large and negative:
   ``Phi(x)`` underflows and ``W`` is a difference of two nearly equal
   numbers.  For an upset (a much weaker team beating a much stronger one)
   ``x`` reaches several tens of standard deviations, which is exactly where
   the naive formulas divide by zero or produce a ``W`` outside ``(0, 1)``.
   The draw case has the same problem: ``1 - W`` is the difference of large
   nearly equal terms.

   This module evaluates the same quantities using

   * an accurate normal CDF based on :func:`math.erfc`,
   * the asymptotic (Mills ratio) expansion of the normal tail beyond
     :data:`TAIL` standard deviations, and
   * algebraic rearrangements of the draw statistics that avoid the
     catastrophic cancellation,

   and always returns the complement ``1 - W`` directly.  ``1 - W`` is the
   denominator of the truncation message, so returning it directly keeps the
   update finite and positive however deep the tail is.

   The functions take already-normalized arguments (the team difference and
   the draw margin divided by the standard deviation of the difference), so
   they are invariant under a change of the rating scale.

"""
from __future__ import absolute_import

import math


__all__ = ['TAIL', 'win_stats', 'draw_stats']


#: Beyond this many standard deviations the tail expansion is used.
TAIL = 8.0

_SQRT2 = math.sqrt(2.0)
_LOG_2PI_HALF = 0.5 * math.log(2.0 * math.pi)

# Terms kept in the Mills-ratio asymptotic series.  For u = 1/T**2 with
# T >= TAIL the first neglected term is below double precision.
_ORDER = 60

# Mills ratio series:  S(u) = 1 - u + 3 u^2 - 15 u^3 + ...
# with coefficients s_k = (-1)^k (2k-1)!!.  Phi(-T)/phi(T) = S(1/T^2)/T.
_SCOEF = [1.0]
for _k in range(1, _ORDER):
    _SCOEF.append(-(2 * _k - 1) * _SCOEF[-1])

# Coefficients of S(u) - 1, used where S is close to one.
_DCOEF = _SCOEF[1:]

# qser(u) = 1 - 3 u + 15 u^2 - ... with (-1)^k (2k+1)!!, the series of 1/S^2.
# For the win case 1 - W = (S^2 - qser) / S^2, whose numerator has no
# cancellation.
_QSER = [1.0]
for _k in range(1, _ORDER):
    _QSER.append(-(2 * _k + 1) * _QSER[-1])

_S2_MINUS_Q = [0.0] * _ORDER
for _i in range(_ORDER):
    for _j in range(_ORDER - _i):
        _S2_MINUS_Q[_i + _j] += _SCOEF[_i] * _SCOEF[_j]
for _k in range(_ORDER):
    _S2_MINUS_Q[_k] -= _QSER[_k]


def _horner(coefficients, x):
    result = 0.0
    for coefficient in reversed(coefficients):
        result = result * x + coefficient
    return result


def _phi(x):
    """Standard normal density."""
    return math.exp(-0.5 * x * x - _LOG_2PI_HALF)


def _Phi(x):
    """Standard normal cumulative distribution, accurate into the tail."""
    return 0.5 * math.erfc(-x / _SQRT2)


def _mills(T):
    """``M(T) = Phi(-T) / phi(T)`` for ``T > 0``."""
    if T < 27.0:
        return 0.5 * math.erfc(T / _SQRT2) * math.exp(0.5 * T * T + _LOG_2PI_HALF)
    return _horner(_SCOEF, 1.0 / (T * T)) / T


def _mills_minus_one(T):
    """``T * M(T) - 1 = S(1/T^2) - 1``, cancellation free."""
    if T < 27.0:
        return T * _mills(T) - 1.0
    u = 1.0 / (T * T)
    return u * _horner(_DCOEF, u)


def _positive(value, fallback):
    """Clamps a message denominator to a strictly positive finite float."""
    if value > 0.0 and value != float('inf'):
        return value
    return fallback


def win_stats(x):
    """Returns ``(V, 1 - W)`` for the non-draw truncation.

    ``x = (mu_winner - mu_loser - draw_margin) / sigma`` (normalized).
    """
    if x >= -TAIL:
        v = _phi(x) / _Phi(x)
        return v, _positive(1.0 - v * (v + x), 1e-300)
    # x = -T, T >= TAIL:
    #   V     = phi(x)/Phi(x) = T / S(u)
    #   1 - W = (S(u)^2 - qser(u)) / S(u)^2,  u = 1/T^2.
    # Both expansions are free of cancellation.
    t = -x
    u = 1.0 / (t * t)
    s = 1.0 + u * _horner(_DCOEF, u)
    one_minus_w = _horner(_S2_MINUS_Q, u) / (s * s)
    return t / s, _positive(one_minus_w, 1e-300)


def _draw_direct(a, m):
    """Draw statistics for a moderate advantage ``a = |diff|``.

    Returns ``(v_abs, 1 - W)`` with ``v_abs`` the magnitude of the mean shift
    for the team that is ahead (``diff > 0``); the caller applies the sign.
    """
    upper = m - a
    lower = -m - a
    denominator = _Phi(upper) - _Phi(lower)
    if denominator <= 0.0:
        # Degenerate margin (draw_probability == 0); leaves the message as-is.
        return 0.0, 1.0
    numerator = _phi(lower) - _phi(upper)
    v = numerator / denominator
    w = v * v + (upper * _phi(upper) - lower * _phi(lower)) / denominator
    return v, _positive(1.0 - w, 1e-300)


def _draw_tail(a, m):
    """Draw statistics for a large advantage ``a`` (``a - m >= TAIL``).

    With ``T1 = a - m``, ``T2 = a + m``, ``q = T1 / T2`` and
    ``R = exp(-2 a m)``, the truncation simplifies to

        X = M(T1) - R M(T2)
        V = -(1 - R) / X
        1 - W = (X^2 + (T1 - T2 R) X - (1 - R)^2) / X^2.

    ``X`` is small and close to ``1 - R``, so both ``X`` and the numerator
    are expanded in terms of the *differences* ``d = T1 X - (1 - R)`` and
    ``g = (1 - R) - 2 m R T1``, which are computed from the Mills series and
    ``expm1`` without subtracting nearly equal numbers.
    """
    t1 = a - m
    t2 = a + m
    one_minus_q = 2.0 * m / t2
    log_r = -2.0 * a * m
    r = math.exp(log_r)
    s = -math.expm1(log_r)                  # 1 - R
    # d = T1 X - s = P1 - R q P2 + R (1 - q)
    p1 = _mills_minus_one(t1)
    p2 = _mills_minus_one(t2)
    d = p1 - r * (1.0 - one_minus_q) * p2 + r * one_minus_q
    y = s + d                               # T1 X
    # 1 - W = (y^2 + c T1 y - s^2 T1^2) / y^2,  c = T1 - T2 R.
    # y - s T1 = T1 d, so factoring gives  num = s*g + d*(s*(1+T1^2) + g) + d^2
    # with g = s - 2 m R T1.
    um = 2.0 * a * m
    if um < 2.0:
        g = (-math.expm1(-um) - um * math.exp(-um)) + 2.0 * m * m * r
    else:
        g = s - 2.0 * m * r * t1
    numerator = s * g + d * (s * (1.0 + t1 * t1) + g) + d * d
    denominator = y * y
    if denominator <= 0.0:
        # A vanishing draw margin (draw_probability == 0) with a huge lead
        # degenerates to a certain win; leave the message unchanged.
        return 0.0, 1.0
    one_minus_w = numerator / denominator
    v = -s * t1 / y
    return v, _positive(one_minus_w, 1e-300)


def draw_stats(diff, draw_margin):
    """Returns ``(V, 1 - W)`` for the draw truncation.

    ``diff = mu_team1 - mu_team2`` and ``draw_margin`` are normalized by the
    standard deviation of the difference.
    """
    a = abs(diff)
    if a - draw_margin >= TAIL:
        v, one_minus_w = _draw_tail(a, draw_margin)
    else:
        v, one_minus_w = _draw_direct(a, draw_margin)
    return (-v if diff < 0 else v), one_minus_w
