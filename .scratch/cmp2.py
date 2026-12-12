import sys
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'

def read_rows(fn):
    rows=[]
    for line in open(fn):
        line=line.strip()
        if not line or line.startswith('#'): continue
        p=line.split()
        rows.append((int(float(p[0])),int(float(p[1])),float(p[2]),float(p[3])))
    return rows

def read_csv(fn, dim):
    pts=[]
    for line in open(fn):
        line=line.strip()
        if not line: continue
        p=line.split(',')
        pts.append(tuple(float(x) for x in p[1:1+dim]))
    return pts

def canon_classes(pts):
    seen={}; out=[]
    for i,p in enumerate(pts):
        q=tuple(0.0 if x==0 else x for x in p)
        if q not in seen: seen[q]=len(seen)
        out.append(seen[q])
    return out

def cluster_sets(rows, n, cls):
    sets=[]; m={}
    for t,(a,b,h,s) in enumerate(rows):
        sa = frozenset([cls[a]]) if a < n else m[a]
        sb = frozenset([cls[b]]) if b < n else m[b]
        merged = sa | sb
        m[n+t]=merged
        sets.append((merged,h,s))
    return sets

def compare(fa, fb, csvfn, dim, tol=1e-9):
    """Contract:
       - a 'coincidence merge' (a merge wholly inside one duplicate class)
         may be ordered differently and its height compared only loosely
         (both sides must be <= 1e-9, i.e. numerically zero); the reference's
         centroid rounding can leave up to ~1e-12 there.
       - every other merge must match in cluster contents, height (relative
         error <= tol) and size."""
    ra=read_rows(fa); rb=read_rows(fb)
    pts=read_csv(csvfn,dim); n=len(pts)
    cls=canon_classes(pts)
    if len(ra)!=n-1 or len(rb)!=n-1:
        return f'row count {len(ra)} vs {len(rb)} (n={n})'
    ca=cluster_sets(ra,n,cls); cb=cluster_sets(rb,n,cls)
    for t in range(n-1):
        sa,ha,za = ca[t]; sb,hb,zb = cb[t]
        single_a = (len(sa)==1); single_b = (len(sb)==1)
        if single_a and single_b and ha<=1e-9 and hb<=1e-9:
            continue
        if sa != sb:
            return f'partition differs at merge {t}: A={sorted(sa)[:8]} B={sorted(sb)[:8]} (h {ha} {hb})'
        if abs(ha-hb) > tol*max(abs(ha),abs(hb),1e-300):
            return f'height differs at merge {t}: {ha!r} vs {hb!r}'
        if za != zb:
            return f'size differs at merge {t}: {za} vs {zb}'
    return None
