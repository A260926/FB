#!/usr/bin/env python3
# Correct 1D face-flux fluctuating CH, matching the code's structure.
# Sites 1..N fluid; 0,N+1 walls. K uses dead-link wall rows.
# Dif: Sumesh 4-point. Noise: per-site xi, face Jf=0.5(xi_a+xi_b);
# wall faces zero. A face weight lets us test inner-face corrections.
import math, random

def K_matrix(N, A, kappa):
    L = [[0.0]*N for _ in range(N)]
    for k in range(N):
        L[k][k] = -2.0
        if k > 0: L[k][k-1] = 1.0
        else: L[k][k] += 1.0
        if k < N-1: L[k][k+1] = 1.0
        else: L[k][k] += 1.0
    return [[(A if i==j else 0.0)-kappa*L[i][j] for j in range(N)] for i in range(N)]

def inverse(M):
    n=len(M)
    aug=[M[i][:]+[1.0 if i==j else 0.0 for j in range(n)] for i in range(n)]
    for c in range(n):
        piv=max(range(c,n),key=lambda r:abs(aug[r][c])); aug[c],aug[piv]=aug[piv],aug[c]
        d=aug[c][c]
        for j in range(2*n): aug[c][j]/=d
        for r in range(n):
            if r!=c:
                f=aug[r][c]
                for j in range(2*n): aug[r][j]-=f*aug[c][j]
    return [row[n:] for row in aug]

def simulate(N,A,kappa,M,kT,nsteps,seed,w_inner):
    rng=random.Random(seed); sig=math.sqrt(2*M*kT); phi=[0.0]*N
    def mu(p):
        m=[0.0]*(N+2)
        for k in range(N):
            d2=(p[k-1]-p[k] if k>0 else 0.0)+(p[k+1]-p[k] if k<N-1 else 0.0)
            m[k+1]=A*p[k]-kappa*d2
        return m
    acc=[0.0]*N; burn=nsteps//4
    for it in range(nsteps):
        xi=[rng.gauss(0,sig) for _ in range(N+2)]
        m=mu(phi)
        J=[0.0]*(N-1)
        for f in range(N-1):
            m0=m[f]; m1=m[f+1]; m2=m[f+2]; m3=m[f+3] if f+3<=N else 0.0
            jd=-0.25*M*(m3+m2-m1-m0)
            jn=0.5*(xi[f+1]+xi[f+2])
            # inner face weight: face 0 (between sites1,2) and last
            if f==0 or f==N-2: jn*=w_inner
            J[f]=jd+jn
        new=phi[:]
        for k in range(N):
            jm=J[k-1] if k>0 else 0.0
            jp=J[k] if k<N-1 else 0.0
            new[k]=phi[k]+(jm-jp)
        phi=new
        if it>=burn:
            for k in range(N): acc[k]+=phi[k]*phi[k]
    return [a/(nsteps-burn) for a in acc]

if __name__=="__main__":
    N=32; A,kappa,M,kT=0.01,0.04,0.1,0.0001
    Kinv=inverse(K_matrix(N,A,kappa))
    target=[kT*Kinv[k][k] for k in range(N)]
    bulk=sum(target[2:-2])/(N-4)
    print("theory r1 %.4f r2 %.4f"%(target[0]/bulk,target[1]/bulk))
    for w in (1.0,0.5,0.0):
        meas=simulate(N,A,kappa,M,kT,300000,999,w)
        bm=sum(meas[2:-2])/(N-4)
        print("w_inner %.2f r1 %.4f r2 %.4f  (wall target %.4e meas %.4e)"
              %(w,meas[0]/bm,meas[1]/bm,target[0],meas[0]))
