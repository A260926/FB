import subprocess, os, sys, random, math
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
FC=S+'base_cpp/fc_batch'
V=S+'../cpp/fc_batch'

def write_csv(fn, groups):
    with open(fn,'w') as f:
        for gid, pts in groups:
            for p in pts:
                f.write(gid+','+','.join(repr(float(x)) for x in p)+'\n')

def baseline(method, fn, out):
    r=subprocess.run([FC,method,fn,out],capture_output=True,text=True)
    return r

def mine(fn, dim, out):
    r=subprocess.run([V,'ward',fn,out],capture_output=True,text=True)
    return r

def parse(fn):
    # returns list of groups: (id, n, rows)
    groups=[]
    cur=None
    with open(fn) as f:
        for line in f:
            line=line.strip()
            if line.startswith('# group'):
                p=line.split()
                if cur: groups.append(cur)
                cur={'id':p[2],'n':int(p[3].split('=')[1]),'rows':[],'err':('error=non-finite' in line)}
                continue
            if not line: continue
            if cur is None:
                cur={'id':'?','n':0,'rows':[],'err':False}
            a=line.split()
            cur['rows'].append((int(float(a[0])),int(float(a[1])),float(a[2]),float(a[3])))
            cur['n']+=1
    if cur: groups.append(cur)
    for g in groups:
        if g['id']=='?': g['n']=len(g['rows'])+1
    return groups

def partitions(rows,n):
    m={}; out=[]
    for t,(a,b,h,s) in enumerate(rows):
        sa=m.get(a,frozenset([a]))|m.get(b,frozenset([b]))
        m[n+t]=sa; out.append(sa)
    return out

def compare(ra,rb,n,tol=1e-9,allow_zero_swap=True):
    if len(ra)!=len(rb): return f'row count {len(ra)} vs {len(rb)}'
    pa=partitions(ra,n); pb=partitions(rb,n)
    for t in range(len(ra)):
        a,b,h,s=ra[t]; c,d,h2,s2=rb[t]
        if pa[t]!=pb[t]:
            return f'partition diff at {t}: {sorted(pa[t])[:6]} vs {sorted(pb[t])[:6]}'
        if abs(h-h2)>tol*max(abs(h),abs(h2),1e-300):
            return f'height diff at {t}: {h!r} vs {h2!r}'
        if s!=s2: return f'size diff at {t}: {s} vs {s2}'
    return None

def check_group(gid, pts, dim):
    fn=S+'g.csv'
    write_csv(fn, [(gid,pts)])
    bfn=S+'gb.txt'; mfn=S+'gm.txt'
    rb=baseline('ward',fn,bfn)
    if rb.returncode!=0: return 'baseline failed: '+rb.stderr
    rm=mine(fn,dim,mfn)
    if rm.returncode!=0: return 'mine failed: '+rm.stderr
    Gb=parse(bfn); Gm=parse(mfn)
    if len(Gb)!=1 or len(Gm)!=1: return f'group count {len(Gb)} {len(Gm)}'
    if Gb[0]['err'] or Gm[0]['err']:
        return None if Gb[0]['err']==Gm[0]['err'] else 'nan handling differs'
    import sys as _s
    _s.path.insert(0,S)
    import cmp2
    a=[l for l in open(mfn) if not l.startswith('#') and l.strip()]
    open(S+'tmpmine_'+gid+'.txt','w').write(''.join(a))
    return cmp2.compare(bfn,S+'tmpmine_'+gid+'.txt',fn,dim)

random.seed(7)
# Shape 1: long thin road strip 2D
n=4000
pts=[(t*0.01+random.gauss(0,1e-9), 0.0) for t in range(n)]
print('strip2d', check_group('strip',pts,2))
# Shape 2: strip 3D with elevation
pts=[(t*0.01, random.gauss(0,1e-9), 100+0.001*t) for t in range(n)]
print('strip3d', check_group('strip',pts,3))
# Shape 3: heavy duplicates 2D
base=[(random.uniform(0,100),random.uniform(0,100)) for _ in range(300)]
pts=[base[random.randrange(len(base))] for _ in range(5000)]
print('dupes2d', check_group('dup',pts,2))
# Shape 4: all identical
pts=[(3.5,4.5)]*1000
print('allident', check_group('same',pts,2))
# Shape 5: blobs 3D small
pts=[(random.gauss(0,1),random.gauss(0,1),random.gauss(0,1)) for _ in range(2000)]
print('blob3d', check_group('b',pts,3))
# Shape 6: grid tie-heavy
pts=[(float(i%50),float(i//50)) for i in range(2500)]
print('grid2d', check_group('grid',pts,2))
