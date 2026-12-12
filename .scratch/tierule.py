import subprocess, itertools, math
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'

def run_baseline(pts):
    fn=S+'t.csv'
    with open(fn,'w') as f:
        for i,p in enumerate(pts):
            f.write('g,'+','.join(repr(float(x)) for x in p)+'\n')
    subprocess.run([S+'../cpp/fc_batch','ward',fn,S+'tb.txt'],capture_output=True)
    rows=[]
    for line in open(S+'tb.txt'):
        if line.startswith('#') or not line.strip(): continue
        a=line.split()
        rows.append((int(float(a[0])),int(float(a[1])),float(a[2]),float(a[3])))
    return rows

def partitions(rows,n):
    m={}; out=[]
    for t,(a,b,h,s) in enumerate(rows):
        sa=m.get(a,frozenset([a]))|m.get(b,frozenset([b]))
        m[n+t]=sa; out.append(sa)
    return out

def greedy(pts, rule):
    # clusters: dict id -> (centroid, mass, members, rowindex)
    n=len(pts)
    clusters={i:([float(x) for x in p],1.0,frozenset([i]),i) for i,p in enumerate(pts)}
    live=set(range(n))
    merges=[]
    sizes={i:1.0 for i in range(n)}
    while len(live)>1:
        best=None
        ids=sorted(live)
        for a,b in itertools.combinations(ids,2):
            ca,ma,_,ra=clusters[a]; cb,mb,_,rb=clusters[b]
            s=sum((x-y)**2 for x,y in zip(ca,cb))
            d=s*ma*mb/(ma+mb)
            i,j=(ra,rb) if ra<rb else (rb,ra)
            key=rule(d,i,j,a,b)
            if best is None or key<best[0]:
                best=(key,d,a,b,i,j)
        key,d,a,b,i,j=best
        ca,ma,fa,_=clusters[a]; cb,mb,fb,_=clusters[b]
        s=d*(ma+mb)/(ma*mb)
        newc=[(x*ma+y*mb)/(ma+mb) for x,y in zip(ca,cb)]
        # survivor is cluster with larger rowindex
        if clusters[a][3]>clusters[b][3]: a,b=b,a
        # now b has larger rowindex
        newid=n+len(merges)
        clusters[newid]=(newc,ma+mb,fa|fb,max(clusters[a][3],clusters[b][3]))
        del clusters[a]; del clusters[b]
        live.discard(a); live.discard(b); live.add(newid)
        merges.append((i,j,math.sqrt(2*d),ma+mb,frozenset([i,j])))
    return merges

def greedy_trees(pts, rule):
    n=len(pts)
    clusters={i:([float(x) for x in p],1.0,frozenset([i]),i) for i,p in enumerate(pts)}
    live=set(range(n))
    out=[]
    while len(live)>1:
        best=None
        ids=sorted(live)
        for a,b in itertools.combinations(ids,2):
            ca,ma,_,ra=clusters[a]; cb,mb,_,rb=clusters[b]
            s=sum((x-y)**2 for x,y in zip(ca,cb))
            d=s*ma*mb/(ma+mb)
            key=rule(d,ra,rb,a,b)
            if best is None or key<best[0]:
                best=(key,d,a,b)
        key,d,a,b=best
        ca,ma,fa,ra=clusters[a]; cb,mb,fb,rb=clusters[b]
        if ra>rb: a,b=b,a; ca,ma,fa,ra=cb,mb,fb,rb
        # survivor b
        newid=n+len(out)
        newc=[(x*ma+y*mb)/(ma+mb) for x,y in zip(ca,cb)]
        clusters[newid]=(newc,ma+mb,fa|fb,max(ra,rb))
        del clusters[a]; del clusters[b]
        live.discard(a); live.discard(b); live.add(newid)
        out.append((fa|fb, math.sqrt(2*d), ma+mb))
    return out

def compare_sets(a,b):
    # a,b lists of (frozenset, height, size)
    if len(a)!=len(b): return 'len'
    for t,((fa,ha,sa),(fb,hb,sb)) in enumerate(zip(a,b)):
        if fa!=fb: return f'set diff at {t}'
        if abs(ha-hb)>1e-9*max(abs(ha),abs(hb),1e-300): return f'h at {t}: {ha} {hb}'
        if sa!=sb: return f'size at {t}'
    return None

def baseline_sets(rows,n):
    parts=partitions(rows,n)
    return [(parts[t],rows[t][2],rows[t][3]) for t in range(len(rows))]

cases={}
cases['line5']=[(float(i),0.0) for i in range(5)]
cases['line7']=[(float(i),0.0) for i in range(7)]
cases['grid3x3']=[(float(i),float(j)) for i in range(3) for j in range(3)]
cases['grid4x4']=[(float(i),float(j)) for i in range(4) for j in range(4)]
cases['line6_2d']=[(float(i),0.5*i) for i in range(6)]
cases['dup']=[(0.0,0.0),(0.0,0.0),(1.0,0.0),(1.0,0.0),(2.0,0.0)]
cases['sq']=[(0.,0.),(1.,0.),(0.,1.),(1.,1.)]

for name,pts in cases.items():
    rows=run_baseline(pts)
    bs=baseline_sets(rows,len(pts))
    for rulename,rule in [
        ('dist,i,j', lambda d,i,j,a,b:(d,i,j)),
        ('dist,j,i', lambda d,i,j,a,b:(d,j,i)),
        ('dist,id', lambda d,i,j,a,b:(d,a,b)),
        ('dist,idrev', lambda d,i,j,a,b:(d,-a,-b)),
    ]:
        try:
            gs=greedy_trees(pts,rule)
            r=compare_sets(bs,gs)
        except Exception as ex:
            r=f'exc {ex}'
        print(f'{name:9s} {rulename:11s} -> {r}')
    print()
