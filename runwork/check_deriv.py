import math

C1, alpha0, hC, n = 3e-5, 0.05, 0.78, 14.0

def C(h):
    q = (1.0 - h) / (1.0 - hC)
    return C1 * (alpha0 + (1.0 - alpha0) / (1.0 + q**n))

def dC(h):
    q = (1.0 - h) / (1.0 - hC)
    return C1 * (1.0 - alpha0) * n * q**(n-1) / ((1.0 + q**n)**2 * (1.0 - hC))

worst_abs = 0.0
worst_rel = 0.0
for k in range(2001):
    h = 0.5 + 0.499 * (k / 2000.0)
    eps = 1e-6 * max(1.0 - h, 1e-4)  # step scaled to local curvature, stays inside [0,1]
    fd = (C(h+eps) - C(h-eps)) / (2*eps)
    an = dC(h)
    worst_abs = max(worst_abs, abs(fd-an))
    if abs(an) > 1e-10:
        worst_rel = max(worst_rel, abs(fd-an)/abs(an))
print("worst ABS error: %.3e" % worst_abs)
print("worst REL error (where dC>1e-10): %.3e" % worst_rel)
