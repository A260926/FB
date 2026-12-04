# Simulate the original seekable mainenc schedule vs the planned stream hook.

cd1=[0]; cd2=[1,0]; cd4=[3,1,0,2]; cd8=[7,3,1,5,0,2,4,6]; cd16=[15,7,3,11,1,5,9,13,0,2,4,6,8,10,12,14]
CD={1:cd1,2:cd2,4:cd4,8:cd8,16:cd16}
def log2i(n): return n.bit_length()-1

def reorder_offset(k, sg, dyadic):
    if dyadic and sg>1:
        return CD[sg][k]-sg+1
    if k==0: return 0
    return k-sg

def seekable_seq(skip, n, T, nrp, dyadic):
    # T = total frames in file; frame_size unit 1; headers 0
    seq=[]
    sg=max(1,nrp+1)
    f0=skip
    while f0 < skip+n and (f0+1) <= T:
        for k in range(sg):
            off=reorder_offset(k,sg,dyadic)
            fn=f0+off
            if fn < skip: continue
            seq.append(fn-skip)
        if (((f0+sg+1) > T) or (f0+sg >= skip+n)) and sg>=2:
            sg=1; nrp=0
        f0 += sg
    return seq

def stream_seq(skip, n, M, nrp, dyadic):
    # M = complete segment frames available after consuming skip frames (T=skip+M)
    # window provider: get(rel) ok iff rel < M; probe(rel) ensure -> missing iff rel>=M
    seq=[]
    sg=max(1,nrp+1)
    f0=skip
    eof=False
    while f0 < skip+n:
        for k in range(sg):
            off=reorder_offset(k,sg,dyadic)
            fn=f0+off
            if fn < skip: continue
            rel=fn-skip
            if rel >= M:   # win_get returns EOF at anchor
                eof=True; break
            seq.append(rel)
        if eof: break
        if sg>=2:
            range_done = (f0+sg >= skip+n)
            next_missing=False
            if not range_done:
                next_anchor_rel=(f0+sg)-skip
                if next_anchor_rel >= M:   # probe hits EOF
                    next_missing=True
            if range_done or next_missing:
                sg=1; nrp=0
        f0 += sg
    return seq

if __name__=='__main__':
    import itertools
    fails=0; total=0
    for skip in (0,1,2,4):
        for n in (1,2,3,4,5,6,7,8,9,10,12,16,17,32):
            for nrp,dy in [(0,1),(1,1),(3,1),(7,1),(15,1),(3,0),(7,0)]:
                for M in range(0, min(n,20)+1):
                    T=skip+M
                    a=seekable_seq(skip,n,T,nrp,dy)
                    b=stream_seq(skip,n,M,nrp,dy)
                    total+=1
                    if a!=b:
                        fails+=1
                        print(f"MISMATCH skip={skip} n={n} M={M} nrp={nrp} dy={dy}: seek={a} stream={b}")
    print(f"compared {total} cases, fails={fails}")
    # show key goldens
    for args in [(0,9,9,3,1),(0,6,6,3,1),(0,4,4,3,1),(0,5,5,3,1),(0,16,16,7,1),(0,16,16,15,1),
                 (0,16,16,1,1),(0,16,16,3,0),(2,9,9,3,1),(4,8,8,3,1),(0,9,5,3,1),(0,9,7,3,1),
                 (0,16,7,7,1),(2,9,7,3,1)]:
        sk,n,M,nrp,dy=args
        print(args, "seek=",seekable_seq(sk,n,sk+M,nrp,dy), "stream=",stream_seq(sk,n,M,nrp,dy))
