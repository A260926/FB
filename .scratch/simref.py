import sys, math

def sq(p, q):
    return sum((a-b)*(a-b) for a,b in zip(p,q))

def sim_ward(X):
    """Faithful simulation of fastcluster generic_linkage_vector<WARD> for D dims.
    Returns list of (row1,row2,height,size) with row_repr semantics."""
    N=len(X)
    D=len(X[0])
    # point array (active centroids) as in point_dissimilarity: positions for rows
    # fastcluster merges "in place": merge_inplace(idx1,idx2) writes centroid to idx2.
    pos=[list(p) for p in X]
    members=[1]*(2*N-1)
    # ward distance between rows i,j (both < N are original or updated in place)
    def ward(i,j):
        mi=members[i]; mj=members[j]
        return sq(pos[i],pos[j])*mi*mj/(mi+mj)
    N_1=N-1
    # mindist / n_nghbr init: n_nghbr[i]=argmin_{j>i}, mindist= min/2
    mindist=[0.0]*N_1
    nn=[0]*N_1
    for i in range(N_1):
        m=float('inf'); idx=i+1
        for j in range(i+1,N):
            t=ward(i,j)
            if t<m: m=t; idx=j
        mindist[i]=m*0.5
        nn[i]=idx
    # binary min heap over A=mindist, indices I, R (as fastcluster)
    size=N_1
    I=list(range(size)); R=list(range(size))
    def H(i): return mindist[I[i]]
    def swap(i,j):
        I[i],I[j]=I[j],I[i]; R[I[i]]=i; R[I[j]]=j
    def ugeq(i):
        while True:
            j=2*i+1
            if j>=size: break
            if H(j)>=H(i):
                j+=1
                if j>=size or H(j)>=H(i): break
            elif j+1<size and H(j+1)<H(j): j+=1
            swap(i,j); i=j
    def uleq(i):
        while i>0 and H(i)<H(((i-1)>>1)):
            j=(i-1)>>1; swap(i,j); i=j
    def heapify():
        for idx in range(size//2,0,-1): ugeq(idx-1)
    def argmin(): return I[0]
    def heap_pop():
        nonlocal size
        size-=1
        I[0]=I[size]; R[I[0]]=0; ugeq(0)
    def update_leq(idx,val):
        mindist[idx]=val; uleq(R[idx])
    def update_geq(idx,val):
        mindist[idx]=val; ugeq(R[idx])
    def update(idx,val):
        if val<=mindist[idx]: update_leq(idx,val)
        else: update_geq(idx,val)
    heapify()
    # active linked list
    start=0
    succ=list(range(1,N+1)); pred=list(range(-1,N))
    def remove(i):
        nonlocal start
        if i==start: start=succ[i]
        else:
            succ[pred[i]]=succ[i]; pred[succ[i]]=pred[i]
        succ[i]=0
    row_repr=list(range(N))
    out=[]
    for step in range(N_1):
        idx1=argmin()
        while succ[nn[idx1]]==0:
            nn[idx1]=j=succ[idx1]
            m=ward(idx1,j)
            j=succ[j]
            while j<N:
                t=ward(idx1,j)
                if t<m: m=t; nn[idx1]=j
                j=succ[j]
            update_geq(idx1,m)
            idx1=argmin()
        heap_pop()
        idx2=nn[idx1]
        size1=members[idx1]; size2=members[idx2]
        members[idx2]+=members[idx1]
        out.append((row_repr[idx1],row_repr[idx2],mindist[idx1]))
        remove(idx1)
        row_repr[idx2]=N+step
        # update distances in place; merge centroid into idx2
        mi=size1; mj=size2
        for d in range(D):
            pos[idx2][d]=(pos[idx1][d]*mi+pos[idx2][d]*mj)/(mi+mj)
        members[idx2]=mi+mj  # already
        # we approximated: update only nn bookkeeping like fastcluster range loops
        j=start
        while j<idx1:
            if nn[j]==idx2: nn[j]=idx1
            j=succ[j]
        while j<idx2:
            if ward(j,idx2) < mindist[j]:
                update_leq(j,ward(j,idx2)); nn[j]=idx2
            elif nn[j]==idx2: nn[j]=idx1
            j=succ[j]
        if idx2<N_1:
            nn[idx2]=j=succ[idx2]
            m=ward(idx2,j)
            j=succ[j]
            while j<N:
                t=ward(idx2,j)
                if t<m: m=t; nn[idx2]=j
                j=succ[j]
            update(idx2,m)
    return out

if __name__=='__main__':
    cases={
      'line5':[(float(i),0.0) for i in range(5)],
      'line6':[(float(i),0.0) for i in range(6)],
      'line7':[(float(i),0.0) for i in range(7)],
      'grid3':[(float(i),float(j)) for i in range(3) for j in range(3)],
    }
    for name,X in cases.items():
        print(name)
        for r in sim_ward(X): print('  ',r)
