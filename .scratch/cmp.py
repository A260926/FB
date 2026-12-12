import sys, random

def read_linkage(fn):
    rows=[]
    with open(fn) as f:
        for line in f:
            line=line.strip()
            if not line or line.startswith('#'): continue
            p=line.split()
            rows.append((int(float(p[0])),int(float(p[1])),float(p[2]),float(p[3])))
    return rows

def partitions(rows,n):
    # cluster id -> frozenset
    m={}
    out=[]
    for t,(a,b,h,s) in enumerate(rows):
        sa=m.get(a,frozenset([a]))|m.get(b,frozenset([b]))
        m[n+t]=sa
        out.append(sa)
    return out

def main():
    fa,fb,n=sys.argv[1],sys.argv[2],int(sys.argv[3])
    ra,rb=read_linkage(fa),read_linkage(fb)
    if len(ra)!=len(rb):
        print(f"row count differs {len(ra)} vs {len(rb)}"); return 1
    if len(ra)!=n-1:
        print(f"expected {n-1} rows, got {len(ra)}"); return 1
    pa=partitions(ra,n); pb=partitions(rb,n)
    seen=set(range(n))
    for t,(a,b,h,s) in enumerate(ra):
        if a not in seen or b not in seen:
            print(f"A: forward reference at row {t}: {a},{b}"); return 1
        if a>=b: print(f"A: label order at row {t}"); return 1
        seen.add(n+t)
    seen=set(range(n))
    for t,(a,b,h,s) in enumerate(rb):
        if a not in seen or b not in seen:
            print(f"B: forward reference at row {t}: {a},{b}"); return 1
        if a>=b: print(f"B: label order at row {t}"); return 1
        seen.add(n+t)
    for t in range(n-1):
        a,b,h,s=ra[t]; a2,b2,h2,s2=rb[t]
        if pa[t]!=pb[t]:
            print(f"partition differs at merge {t}: A={sorted(pa[t])[:8]} B={sorted(pb[t])[:8]} heights {h} vs {h2}")
            # find first level at which partitions match up to
            return 1
        if abs(h-h2)>1e-9*max(abs(h),abs(h2),1e-300):
            print(f"height differs at merge {t}: {h!r} vs {h2!r}"); return 1
        if s!=s2:
            print(f"size differs at merge {t}: {s} vs {s2}"); return 1
    print(f"OK identical merges ({n-1} rows)")
    return 0

sys.exit(main())
