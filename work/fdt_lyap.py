#!/usr/bin/env python3
# Exact equilibrium covariance of the code-style fluctuating CH update
# via the discrete Lyapunov equation  C = IB C IB^T + Q, solved by
# Kronecker linear algebra on a small box. Self-checks on a periodic box
# first, where FDT must hold exactly.
import math

def zeros(n, m=None):
    m = n if m is None else m
    return [[0.0]*m for _ in range(n)]

def matmul(A, B):
    n, m, p = len(A), len(B), len(B[0])
    C = zeros(n, p)
    for i in range(n):
        Ai, Ci = A[i], C[i]
        for k in range(m):
            a = Ai[k]
            if a:
                Bk = B[k]
                for j in range(p):
                    Ci[j] += a*Bk[j]
    return C

def transpose(A):
    return [list(r) for r in zip(*A)]

def invert(M):
    n = len(M)
    aug = [M[i][:]+[1.0 if i == j else 0.0 for j in range(n)] for i in range(n)]
    for c in range(n):
        piv = max(range(c, n), key=lambda r: abs(aug[r][c]))
        aug[c], aug[piv] = aug[piv], aug[c]
        d = aug[c][c]
        for j in range(2*n): aug[c][j] /= d
        for r in range(n):
            if r != c:
                f = aug[r][c]
                if f:
                    for j in range(2*n): aug[r][j] -= f*aug[c][j]
    return [row[n:] for row in aug]

def lyapunov(IB, Q):
    # Solve C - IB C IB^T = Q  =>  (I - kron(IB,IB)) vec(C) = vec(Q)
    N = len(IB)
    A = zeros(N*N)
    b = [0.0]*(N*N)
    for i in range(N):
        for j in range(N):
            row = i*N + j
            A[row][row] = 1.0
            for p in range(N):
                for q in range(N):
                    A[row][p*N+q] -= IB[i][p]*IB[j][q]
            b[row] = Q[i][j]
    x = matmul(invert(A), [[v] for v in b])
    C = zeros(N)
    for i in range(N):
        for j in range(N):
            C[i][j] = x[i*N+j][0]
    return C

class Box:
    def __init__(self, Nx, Ny, Nz, walls):
        self.Nx, self.Ny, self.Nz, self.walls = Nx, Ny, Nz, walls
        self.fluid = [(i, j, k) for i in range(1, Nx+1) for j in
                      range(1, Ny+1) for k in range(1, Nz+1)]
        self.N = len(self.fluid)
        self.sid = {c: n for n, c in enumerate(self.fluid)}
        self.faces = []
        for c in self.fluid:
            i, j, k = c
            for a, d in enumerate(((1,0,0),(0,1,0),(0,0,1))):
                ni, nj, nk = i+d[0], j+d[1], k+d[2]
                if a < 2:
                    ni = 1+(ni-1) % Nx if a == 0 else ni
                    nj = 1+(nj-1) % Ny if a == 1 else nj
                if 1 <= ni <= Nx and 1 <= nj <= Ny and 1 <= nk <= Nz:
                    self.faces.append((a, self.sid[c], self.sid[(ni,nj,nk)]))
        self.F = len(self.faces)
        self.fmap = {(a, lo): fi for fi, (a, lo, hi) in enumerate(self.faces)}

    def shift(self, s, a, d):
        i, j, k = self.fluid[s]
        dd = ((1,0,0),(0,1,0),(0,0,1))[a]
        ni, nj, nk = i+d*dd[0], j+d*dd[1], k+d*dd[2]
        if a == 0: ni = 1+(ni-1) % self.Nx
        if a == 1: nj = 1+(nj-1) % self.Ny
        if 1 <= ni <= self.Nx and 1 <= nj <= self.Ny and 1 <= nk <= self.Nz:
            return self.sid[(ni,nj,nk)]
        return None

    def build_K(self, A, kappa):
        N = self.N; K = zeros(N); r9 = 1.0/9.0
        for c in self.fluid:
            i, j, k = c; s = self.sid[c]
            for di in (-1,0,1):
                for dj in (-1,0,1):
                    for dk in (-1,0,1):
                        if di == 0 and dj == 0 and dk == 0: continue
                        ni, nj, nk = i+di, j+dj, k+dk
                        ni = 1+(ni-1) % self.Nx
                        nj = 1+(nj-1) % self.Ny
                        if not (1 <= nk <= self.Nz): continue
                        n = self.sid[(ni,nj,nk)]
                        K[s][n] += -kappa*r9
                        K[s][s] -= -kappa*r9
            K[s][s] += A
        return K

    def ops(self, K, M, kT):
        N, F = self.N, self.F
        G, H = zeros(F, N), zeros(F, N)
        for fi, (a, lo, hi) in enumerate(self.faces):
            H[fi][lo] += 0.5; H[fi][hi] += 0.5
            for s, w in ((self.shift(lo,a,-2),-0.25),(self.shift(lo,a,-1),-0.25),
                         (hi,0.25),(self.shift(hi,a,1),0.25)):
                if s is not None: G[fi][s] += w
        D = zeros(N, F)
        for c in self.fluid:
            i, j, k = c; s = self.sid[c]
            for a, d in enumerate(((1,0,0),(0,1,0),(0,0,1))):
                ni, nj, nk = i+d[0], j+d[1], k+d[2]
                if a == 0: ni = 1+(ni-1) % self.Nx
                if a == 1: nj = 1+(nj-1) % self.Ny
                if 1 <= ni <= self.Nx and 1 <= nj <= self.Ny and 1 <= nk <= self.Nz:
                    D[s][self.fmap[(a,s)]] -= 1.0
                pi, pj, pk = i-d[0], j-d[1], k-d[2]
                if a == 0: pi = 1+(pi-1) % self.Nx
                if a == 1: pj = 1+(pj-1) % self.Ny
                if 1 <= pi <= self.Nx and 1 <= pj <= self.Ny and 1 <= pk <= self.Nz:
                    D[s][self.fmap[(a, self.sid[(pi,pj,pk)])]] += 1.0
        B = matmul(matmul(D, G), K)
        for r in range(N):
            for c in range(N): B[r][c] *= -M
        var = 2*M*kT
        W = [[var if s == t else 0.0 for t in range(N)] for s in range(N)]
        DH = matmul(D, H)
        Q = matmul(matmul(DH, W), transpose(DH))
        I = [[1.0 if i == j else 0.0 for j in range(N)] for i in range(N)]
        IB = [[I[i][j]+B[i][j] for j in range(N)] for i in range(N)]
        return IB, Q

if __name__ == "__main__":
    A, kappa, M, kT = 0.01, 0.04, 0.1, 0.0001
    for walls in (False, True):
        b = Box(2, 2, 5, walls)
        K = b.build_K(A, kappa)
        IB, Q = b.ops(K, M, kT)
        C = lyapunov(IB, Q)
        Kinv = invert(K)
        def diag(k):
            vals = [C[b.sid[(i,j,k)]][b.sid[(i,j,k)]]
                    for i in range(1, b.Nx+1) for j in range(1, b.Ny+1)]
            th = [kT*Kinv[b.sid[(i,j,k)]][b.sid[(i,j,k)]]
                  for i in range(1, b.Nx+1) for j in range(1, b.Ny+1)]
            return sum(vals)/len(vals), sum(th)/len(th)
        print("walls=%s" % walls)
        for k in range(1, b.Nz+1):
            m, t = diag(k)
            print("  plane %d meas %.4e theory %.4e ratio %.4f" % (k, m, t, m/t))
