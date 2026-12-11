#!/usr/bin/env python3
# Exact discrete FDT analysis of the code's fluctuating CH scheme on a
# small 3D box with flat walls normal to z. Dense pure-Python linear
# algebra; the box is deliberately small.
#
# Sites: fluid (i,j,k), 1..Nx,1..Ny,1..Nz. Boundary planes k=0,Nz+1.
# K = A I - kappa L, L = dead-link 27pt Laplacian.
# phi' = (I + B) phi + eta, B = -M D G K, eta = -D H xi,
# with Sumesh face operator G, face-averaging H and site divergence D
# (wall faces closed). xi has per-axis covariance 2 M kT I.
import math

def zeros(n, m=None):
    m = n if m is None else m
    return [[0.0] * m for _ in range(n)]

def matmul(A, B):
    n = len(A); p = len(B[0]); m = len(B)
    C = zeros(n, p)
    for i in range(n):
        Ai = A[i]
        Ci = C[i]
        for kk in range(m):
            a = Ai[kk]
            if a:
                Bk = B[kk]
                for j in range(p):
                    Ci[j] += a * Bk[j]
    return C

def transpose(A):
    return [list(row) for row in zip(*A)]

def invert(M):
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
                if f:
                    for j in range(2 * n):
                        aug[r][j] -= f * aug[col][j]
    return [row[n:] for row in aug]

def build(Nx, Ny, Nz, A, kappa, M, kT):
    def sid(i, j, k):
        return ((i - 1) * Ny + (j - 1)) * Nz + (k - 1)
    N = Nx * Ny * Nz
    fluid = [(i, j, k) for i in range(1, Nx + 1) for j in range(1, Ny + 1)
             for k in range(1, Nz + 1)]
    def isfluid(i, j, k):
        return 1 <= i <= Nx and 1 <= j <= Ny and 1 <= k <= Nz

    # K = A I - kappa L, dead-link 27pt
    K = zeros(N)
    r9 = 1.0 / 9.0
    for (i, j, k) in fluid:
        s = sid(i, j, k)
        for di in (-1, 0, 1):
            for dj in (-1, 0, 1):
                for dk in (-1, 0, 1):
                    if di == 0 and dj == 0 and dk == 0:
                        continue
                    ni, nj, nk = i + di, j + dj, k + dk
                    # periodic wrap in x,y
                    ni = 1 + (ni - 1) % Nx
                    nj = 1 + (nj - 1) % Ny
                    if not isfluid(ni, nj, nk):
                        continue  # dead wall link
                    n = sid(ni, nj, nk)
                    K[s][n] += -kappa * r9
                    K[s][s] -= -kappa * r9
        K[s][s] += A
    # Faces: list of (axis, site index of the 'lower' site a, upper site b)
    faces = []
    for (i, j, k) in fluid:
        for a, (di, dj, dk) in enumerate(((1, 0, 0), (0, 1, 0), (0, 0, 1))):
            ni, nj, nk = i + di, j + dj, k + dk
            if a == 0:
                ni = 1 + (ni - 1) % Nx
            if a == 1:
                nj = 1 + (nj - 1) % Ny
            if not isfluid(ni, nj, nk):
                continue  # closed wall face
            faces.append((a, sid(i, j, k), sid(ni, nj, nk)))
    F = len(faces)
    # G: mu(site) -> face gradient argument; Jd = -M G mu
    # Sumesh: face a between r and r+1 uses mu(r+1)+mu(r)-mu(r-1)-mu(r-2))/4
    G = zeros(F, N)
    H = zeros(F, N)
    for fi, (a, lo, hi) in enumerate(faces):
        H[fi][lo] += 0.5
        H[fi][hi] += 0.5
        # indices along axis a with periodic handling in x,y; z wall closed
        # locate coordinates of lo
        # build the four site indices lo-1,lo,hi(=lo+1),hi+1 along axis a
        def shift(s, d):
            ii, jj, kk = fluid[s]
            if a == 0:
                ii = 1 + (ii - 1 + d) % Nx
            elif a == 1:
                jj = 1 + (jj - 1 + d) % Ny
            else:
                kk += d
            if not isfluid(ii, jj, kk):
                return None
            return sid(ii, jj, kk)
        sm1 = shift(lo, -1)
        sm2 = shift(lo, -2)
        sp1 = hi
        sp2 = shift(hi, +1)
        for s, w in ((sm2, -0.25), (sm1, -0.25), (sp1, +0.25), (sp2, +0.25)):
            if s is not None:
                G[fi][s] += w
    # D: face -> site divergence (site s gets face at + minus face at -)
    D = zeros(N, F)
    # map face by (axis, lower site)
    fmap = {(a, lo): fi for fi, (a, lo, hi) in enumerate(faces)}
    for (i, j, k) in fluid:
        s = sid(i, j, k)
        for a, (di, dj, dk) in enumerate(((1, 0, 0), (0, 1, 0), (0, 0, 1))):
            ni, nj, nk = i + di, j + dj, k + dk
            if a == 0:
                ni = 1 + (ni - 1) % Nx
            if a == 1:
                nj = 1 + (nj - 1) % Ny
            if isfluid(ni, nj, nk):
                D[s][fmap[(a, s)]] -= 1.0          # outgoing: site loses flux
            # incoming face = face whose lower site is the neighbour behind
            pi, pj, pk = i - di, j - dj, k - dk
            if a == 0:
                pi = 1 + (pi - 1) % Nx
            if a == 1:
                pj = 1 + (pj - 1) % Ny
            if isfluid(pi, pj, pk):
                ps = sid(pi, pj, pk)
                D[s][fmap[(a, ps)]] += 1.0
    B = matmul(matmul(D, G), K)
    for r in range(N):
        for c in range(N):
            B[r][c] *= -M
    # Actual noise covariance: eta = -D H xi; 3 axes each cov 2MkT I
    W = zeros(N)
    for s in range(N):
        W[s][s] = 2.0 * M * kT
    DH = matmul(D, H)
    Qact = matmul(matmul(DH, W), transpose(DH))
    # Target equilibrium covariance and required Q
    Kinv = invert(K)
    C = [[kT * Kinv[i][j] for j in range(N)] for i in range(N)]
    I = [[1.0 if i == j else 0.0 for j in range(N)] for i in range(N)]
    IB = [[I[i][j] + B[i][j] for j in range(N)] for i in range(N)]
    IBt = transpose(IB)
    Qreq = [[C[i][j] - matmul(matmul(IB, C), IBt)[i][j] for j in range(N)]
            for i in range(N)]
    return fluid, sid, N, K, B, Qact, Qreq, C, D, H, G

if __name__ == "__main__":
    Nx, Ny, Nz = 2, 2, 6
    A, kappa, M, kT = 0.01, 0.04, 0.1, 0.0001
    fluid, sid, N, K, B, Qact, Qreq, C, D, H, G = build(
        Nx, Ny, Nz, A, kappa, M, kT)
    # plane-wise diagonal comparison
    def plane_of(s):
        return fluid[s][2]
    print("site plane   Qact_diag      Qreq_diag      ratio   C_diag(theory)")
    for s in range(N):
        if fluid[s][0] == 1 and fluid[s][1] == 1:
            r = Qact[s][s] / Qreq[s][s] if Qreq[s][s] else float('nan')
            print("%4d  %2d  %.5e  %.5e  %.4f  %.5e"
                  % (s, plane_of(s), Qact[s][s], Qreq[s][s], r, C[s][s]))
