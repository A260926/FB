#!/usr/bin/env python3
# Faithful dense 3D replica of the code's fluctuating CH face-flux
# scheme, used to compute the equilibrium covariance for candidate
# wall-noise rules without rerunning the large simulation.
import math

def zeros(n, m=None):
    m = n if m is None else m
    return [[0.0] * m for _ in range(n)]

def matmul(A, B):
    n, m, p = len(A), len(B), len(B[0])
    C = zeros(n, p)
    for i in range(n):
        Ai, Ci = A[i], C[i]
        for kk in range(m):
            a = Ai[kk]
            if a:
                Bk = B[kk]
                for j in range(p):
                    Ci[j] += a * Bk[j]
    return C

def transpose(A):
    return [list(r) for r in zip(*A)]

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

class Model:
    def __init__(self, Nx, Ny, Nz, A, kappa, M, kT):
        self.Nx, self.Ny, self.Nz = Nx, Ny, Nz
        self.A, self.kappa, self.M, self.kT = A, kappa, M, kT
        self.fluid = [(i, j, k) for i in range(1, Nx + 1) for j in
                      range(1, Ny + 1) for k in range(1, Nz + 1)]
        self.N = len(self.fluid)
        self.sid = {c: n for n, c in enumerate(self.fluid)}
        self._build_faces()
        self.K = self._build_K()

    def isfluid(self, i, j, k):
        return 1 <= i <= self.Nx and 1 <= j <= self.Ny and 1 <= k <= self.Nz

    def wrap(self, i, j, k):
        return (1 + (i - 1) % self.Nx, 1 + (j - 1) % self.Ny, k)

    def _build_faces(self):
        # axis 0,1,2; face lower site lo -> upper hi
        self.faces = []
        for c in self.fluid:
            i, j, k = c
            for a, d in enumerate(((1, 0, 0), (0, 1, 0), (0, 0, 1))):
                ni, nj, nk = self.wrap(i + d[0], j + d[1], k + d[2])
                if self.isfluid(ni, nj, nk):
                    self.faces.append((a, self.sid[c], self.sid[(ni, nj, nk)]))
        self.F = len(self.faces)
        self.fmap = {(a, lo): fi for fi, (a, lo, hi) in enumerate(self.faces)}

    def _build_K(self):
        N = self.N
        K = zeros(N)
        r9 = 1.0 / 9.0
        for c in self.fluid:
            i, j, k = c
            s = self.sid[c]
            for di in (-1, 0, 1):
                for dj in (-1, 0, 1):
                    for dk in (-1, 0, 1):
                        if di == 0 and dj == 0 and dk == 0:
                            continue
                        ni, nj, nk = self.wrap(i + di, j + dj, k + dk)
                        if not self.isfluid(ni, nj, nk):
                            continue
                        n = self.sid[(ni, nj, nk)]
                        K[s][n] += -self.kappa * r9
                        K[s][s] -= -self.kappa * r9
            K[s][s] += self.A
        return K

    def shift(self, s, a, d):
        i, j, k = self.fluid[s]
        dd = ((1, 0, 0), (0, 1, 0), (0, 0, 1))[a]
        ni, nj, nk = self.wrap(i + d * dd[0], j + d * dd[1], k + d * dd[2])
        return self.sid[(ni, nj, nk)] if self.isfluid(ni, nj, nk) else None

    def operators(self, wn1=1.0, wn2=1.0):
        """Return B (deterministic) and Q (noise covariance of update)."""
        N, F = self.N, self.F
        G = zeros(F, N)
        H = zeros(F, N)
        # per-face normal noise amplitude factor (wall-adjacent faces)
        face_amp = [1.0] * F
        for fi, (a, lo, hi) in enumerate(self.faces):
            H[fi][lo] += 0.5
            H[fi][hi] += 0.5
            sm1 = self.shift(lo, a, -1)
            sm2 = self.shift(lo, a, -2)
            sp2 = self.shift(hi, a, +1)
            for s, w in ((sm2, -0.25), (sm1, -0.25), (hi, 0.25),
                         (sp2, 0.25)):
                if s is not None:
                    G[fi][s] += w
            if a == 2:
                klo = self.fluid[lo][2]
                if klo == 1 or klo == self.Nz:  # innermost face
                    face_amp[fi] = wn1
                elif klo == 2 or klo == self.Nz - 1:
                    face_amp[fi] = wn2
        D = zeros(N, F)
        for c in self.fluid:
            i, j, k = c
            s = self.sid[c]
            for a, d in enumerate(((1, 0, 0), (0, 1, 0), (0, 0, 1))):
                ni, nj, nk = self.wrap(i + d[0], j + d[1], k + d[2])
                if self.isfluid(ni, nj, nk):
                    D[s][self.fmap[(a, s)]] -= 1.0
                pi, pj, pk = self.wrap(i - d[0], j - d[1], k - d[2])
                if self.isfluid(pi, pj, pk):
                    ps = self.sid[(pi, pj, pk)]
                    D[s][self.fmap[(a, ps)]] += 1.0
        B = matmul(matmul(D, G), self.K)
        for r in range(N):
            for c2 in range(N):
                B[r][c2] *= -self.M
        # H with per-face normal amplitude on the noise
        Ha = [[H[fi][s] * face_amp[fi] for s in range(N)] for fi in range(F)]
        var = 2.0 * self.M * self.kT
        W = [[var if s == t else 0.0 for t in range(N)] for s in range(N)]
        DHa = matmul(D, Ha)
        Q = matmul(matmul(DHa, W), transpose(DHa))
        return B, Q

    def equilibrium(self, B, Q):
        N = self.N
        I = [[1.0 if i == j else 0.0 for j in range(N)] for i in range(N)]
        IB = [[I[i][j] + B[i][j] for j in range(N)] for i in range(N)]
        # Solve the discrete Lyapunov-like equation C = IB C IB^T + Q
        # by fixed point (scheme is strongly damped, converges quickly).
        C = zeros(N)
        IBt = transpose(IB)
        for _ in range(4000):
            Cn = matmul(matmul(IB, C), IBt)
            for i in range(N):
                for j in range(N):
                    Cn[i][j] += Q[i][j]
            d = max(abs(Cn[i][j] - C[i][j]) for i in range(N) for j in range(N))
            C = Cn
            if d < 1e-14:
                break
        return C

if __name__ == "__main__":
    m = Model(3, 3, 8, 0.01, 0.04, 0.1, 0.0001)
    Kinv = invert(m.K)
    bulk_theory = sum(m.kT * Kinv[s][s] for s in range(m.N)
                      if 3 <= m.fluid[s][2] <= m.Nz - 2)
    bulk_theory /= sum(1 for s in range(m.N) if 3 <= m.fluid[s][2] <= m.Nz - 2)
    print("theory bulk %.5e wall1 ratio %.4f plane2 ratio %.4f"
          % (bulk_theory,
             m.kT * Kinv[m.sid[(1, 1, 1)]][0] / bulk_theory,
             m.kT * Kinv[m.sid[(1, 1, 2)]][0] / bulk_theory))
    for wn1, wn2 in ((1.0, 1.0), (0.0, 1.0), (0.0, 1.5), (0.5, 1.2)):
        B, Q = m.operators(wn1, wn2)
        C = m.equilibrium(B, Q)
        def rat(k):
            v = sum(C[m.sid[(i, j, k)]][m.sid[(i, j, k)]]
                    for i in range(1, m.Nx + 1) for j in range(1, m.Ny + 1))
            return v / (m.Nx * m.Ny) / bulk_theory
        bk = sum(C[s][s] for s in range(m.N) if 3 <= m.fluid[s][2]
                 <= m.Nz - 2) / sum(1 for s in range(m.N)
                                    if 3 <= m.fluid[s][2] <= m.Nz - 2)
        print("wn1 %.2f wn2 %.2f  r1 %.4f r2 %.4f bulk %.5e"
              % (wn1, wn2, rat(1), rat(2), bk))
