#!/usr/bin/env python3
# 1D face-flux Langevin model of the fluctuating Cahn-Hilliard scheme,
# used to understand the wall excess before editing the C code.
#
# Sites 1..N are fluid; 0 and N+1 are boundary (wall) planes.
# K = A I - kappa L, L uses the 27pt-equivalent dead-link wall row
# (bulk row s-26 with s=3 in 1D -> -2,1; wall row s-18 -> ...).
import math
import random

def laplacian_matrix(N, A, kappa):
    # 1D analogue of the 27pt stencil normalised per axis:
    # bulk L phi = phi(k-1) - 2 phi(k) + phi(k+1)
    # wall row with one dead link: L phi(1) = phi(2) - phi(1)
    L = [[0.0] * N for _ in range(N)]
    for k in range(N):
        L[k][k] = -2.0
        if k > 0:
            L[k][k - 1] = 1.0
        else:
            L[k][k] += 1.0   # dead ghost link: row sum -1 instead of -2
        if k < N - 1:
            L[k][k + 1] = 1.0
        else:
            L[k][k] += 1.0
    K = [[(A if i == j else 0.0) - kappa * L[i][j] for j in range(N)]
         for i in range(N)]
    return K

def inverse(M):
    n = len(M)
    aug = [M[i][:] + [1.0 if i == j else 0.0 for j in range(n)] for i in range(n)]
    for col in range(n):
        piv = max(range(col, n), key=lambda r: abs(aug[r][col]))
        aug[col], aug[piv] = aug[piv], aug[col]
        d = aug[col][col]
        for j in range(2 * n):
            aug[col][j] /= d
        for r in range(n):
            if r != col:
                f = aug[r][col]
                for j in range(2 * n):
                    aug[r][j] -= f * aug[col][j]
    return [row[n:] for row in aug]

def simulate(N, A, kappa, M, kT, nsteps, seed, noise_rule, dif_rule):
    """
    Face fluxes Jf[k] for face between fluid sites k and k+1 (k=0..N-2
    in fluid indexing); wall faces (outside) are zero.
    Site update: phi[k] += Jf[k-1] - Jf[k]  (flux into site positive).
    noise_rule: 'zero'   wall faces carry no noise (current code)
                'mirror' wall face noise = adjacent fluid site noise
    """
    rng = random.Random(seed)
    sigma = math.sqrt(2.0 * M * kT)
    phi = [0.0] * N

    def step_rng():
        return [rng.gauss(0.0, sigma) for _ in range(N + 2)]

    def mu_vec(phi):
        # mu = K phi with dead-link wall rows; boundary mu = 0 as in code
        mu = [0.0] * (N + 2)
        for k in range(N):
            d2 = 0.0
            if k > 0:
                d2 += phi[k - 1] - phi[k]
            if k < N - 1:
                d2 += phi[k + 1] - phi[k]
            mu[k + 1] = A * phi[k] - kappa * d2
        return mu

    acc = [0.0] * N
    burn = nsteps // 4
    for it in range(nsteps):
        xi = step_rng()
        mu = mu_vec(phi)
        # index shift: fluid k (0-based) -> site k+1
        Jd = [0.0] * (N - 1)
        Jn = [0.0] * (N - 1)
        for f in range(N - 1):
            # Sumesh 4-point dif flux on face between sites f+1 and f+2:
            # 0.25 M (mu[f+3]+mu[f+2]-mu[f+1]-mu[f])  (1-based sites)
            m0 = mu[f]       # may be boundary mu=0 at f=0 (site0)
            m1 = mu[f + 1]
            m2 = mu[f + 2]
            m3 = mu[f + 3] if f + 3 <= N else 0.0
            Jd[f] = -0.25 * M * (m3 + m2 - m1 - m0)
            # site-averaged noise on the same face
            Jn[f] = 0.5 * (xi[f + 1] + xi[f + 2])
        J = [Jd[f] + Jn[f] for f in range(N - 1)]
        # wall-face noise (no deterministic counterpart)
        jwall_left = 0.0
        jwall_right = 0.0
        if noise_rule == "mirror":
            jwall_left = xi[1]
            jwall_right = xi[N]
        new = phi[:]
        for k in range(N):
            jm = J[k - 1] if k > 0 else jwall_left
            jp = J[k] if k < N - 1 else jwall_right
            new[k] = phi[k] + (jm - jp)
        phi = new
        if it >= burn:
            for k in range(N):
                acc[k] += phi[k] * phi[k]
    navg = nsteps - burn
    return [a / navg for a in acc]

if __name__ == "__main__":
    N = 32
    A, kappa, M, kT = 0.01, 0.04, 0.1, 0.0001
    K = laplacian_matrix(N, A, kappa)
    Kinv = inverse(K)
    target = [kT * Kinv[k][k] for k in range(N)]
    bulk = sum(target[2:-2]) / (N - 4)
    print("theory wall ratio %.4f" % (target[0] / bulk))
    meas = simulate(N, A, kappa, M, kT, 400000, 12345, "code", "code")
    bm = sum(meas[2:-2]) / (N - 4)
    print("model  wall ratio %.4f  (wall %.4e target %.4e)"
          % (meas[0] / bm, meas[0], target[0]))
    print("wall/bulk excess: model %.3f theory 1.000" % (meas[0] / target[0]))
