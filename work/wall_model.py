#!/usr/bin/env python3
# Spectrum of the discrete Gaussian model between flat walls (z),
# 27pt stencil. Tangential translation symmetry lets us reduce to an
# nz x nz block per (kx, ky).
import math

def jacobi_eigen(A, it=200):
    # Cyclic Jacobi for small symmetric matrices; returns eigenvalues only.
    n = len(A)
    a = [row[:] for row in A]
    for _ in range(it):
        off = 0.0
        for p in range(n):
            for q in range(p + 1, n):
                if abs(a[p][q]) < 1e-15:
                    continue
                off += a[p][q] * a[p][q]
                tau = (a[q][q] - a[p][p]) / (2.0 * a[p][q])
                t = (1.0 if tau >= 0 else -1.0) / (abs(tau) + math.sqrt(1.0 + tau * tau))
                c = 1.0 / math.sqrt(1.0 + t * t)
                s = t * c
                for k in range(n):
                    apk = a[p][k]; aqk = a[q][k]
                    a[p][k] = c * apk - s * aqk
                    a[q][k] = s * apk + c * aqk
                for k in range(n):
                    akp = a[k][p]; akq = a[k][q]
                    a[k][p] = c * akp - s * akq
                    a[k][q] = s * akp + c * akq
        if off < 1e-28:
            break
    return [a[i][i] for i in range(n)]

def inverse_diag_block(nz, sxy, mode, A=0.01, kappa=0.04):
    """Return diag of (A - kappa L)^-1 for one (kx,ky) block.
    mode: 'center'  -> ghost plane values = wall site value (current code)
          'mirror'  -> ghost = mirrored fluid site (true Neumann, cosine)
          'renorm'  -> missing-link renormalised stencil
    """
    r9 = 1.0 / 9.0
    L = [[0.0] * nz for _ in range(nz)]
    for k in range(nz):
        for km in (k - 1, k, k + 1):
            if 0 <= km < nz:
                val = r9 * sxy
                if km == k:
                    L[k][k] += val - 3.0  # r9(sxy - 27) bulk diag
                else:
                    L[k][km] += val
    if mode == "center":
        # wall rows: diag r9(sxy - 18) instead of r9(sxy - 27)
        L[0][0] += 9.0 * r9
        L[nz - 1][nz - 1] += 9.0 * r9
    elif mode == "mirror":
        # cosine modes are exact eigenvectors: this is the reference matrix
        pass
    elif mode == "renorm":
        # Remove the 9 dead links and renormalise by the 17 live ones:
        # wall row becomes r9*(17/17-style): rebuild wall rows explicitly.
        # live structure: 8 in-plane links, 9 links to next plane.
        L[0][0] = 0.0
        L[0][1] = 0.0
        L[nz - 1][nz - 1] = 0.0
        L[nz - 1][nz - 2] = 0.0
        # in-plane sum contributes sxy-1 to diagonal, next plane 9 sxy-weighted
        w = 1.0 / 17.0  # normalise by number of live links (26 -> 17)
        L[0][0] = w * (sxy - 1.0 - 17.0)
        L[0][1] = w * sxy
        L[nz - 1][nz - 1] = w * (sxy - 1.0 - 17.0)
        L[nz - 1][nz - 2] = w * sxy
    M = [[(A if i == j else 0.0) - kappa * L[i][j] for j in range(nz)]
         for i in range(nz)]
    ev = jacobi_eigen(M)
    # diagonal of inverse via spectral sum needs eigenvectors; use
    # Gauss-Jordan inversion instead (small matrix).
    n = nz
    aug = [M[i][:] + [1.0 if i == j else 0.0 for j in range(n)] for i in range(n)]
    for col in range(n):
        piv = max(range(col, n), key=lambda r: abs(aug[r][col]))
        aug[col], aug[piv] = aug[piv], aug[col]
        d = aug[col][col]
        for j in range(2 * n):
            aug[col][j] /= d
        for r in range(n):
            if r != col and abs(aug[r][col]) > 0.0:
                f = aug[r][col]
                for j in range(2 * n):
                    aug[r][j] -= f * aug[col][j]
    return [aug[i][n + i] for i in range(n)]

def run(nx, ny, nz, mode, A=0.01, kappa=0.04, kT=0.0001):
    acc = [0.0] * nz
    bulk = 0.0
    for mx in range(nx):
        sx = 1.0 + 2.0 * math.cos(2.0 * math.pi * mx / nx)
        for my in range(ny):
            sy = 1.0 + 2.0 * math.cos(2.0 * math.pi * my / ny)
            d = inverse_diag_block(nz, sx * sy, mode, A, kappa)
            for k in range(nz):
                acc[k] += kT * d[k] / (nx * ny)
    bulk = sum(acc[2:-2]) / (nz - 4)
    return acc, bulk

if __name__ == "__main__":
    for mode in ("center", "mirror", "renorm"):
        acc, bulk = run(8, 8, 32, mode)
        print("mode=%-7s bulk=%.6e  plane1=%.6e ratio1=%.4f  plane2=%.6e ratio2=%.4f"
              % (mode, bulk, acc[0], acc[0] / bulk, acc[1], acc[1] / bulk))
