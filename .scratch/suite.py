import subprocess, sys, os, random, math
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
BASE=S+'base_cpp/fc_batch'
NEW=S+'../cpp/fc_batch'
sys.path.insert(0,S)
import cmp2

def run(bin, method, fn):
    r=subprocess.run([bin,method,fn,S+'o_'+method+'.txt'],capture_output=True,text=True)
    return r

def check(name, groups, dim, methods=('ward',)):
    fn=S+'tcase.csv'
    with open(fn,'w') as f:
        for gid, pts in groups:
            for p in pts:
                f.write(gid+','+','.join(repr(float(x)) for x in p)+'\n')
    bad=[]
    for m in methods:
        rb=run(BASE,m,fn); rn=run(NEW,m,fn)
        if rb.returncode!=0 or rn.returncode!=0:
            bad.append((m,'rc',rb.returncode,rn.returncode,rb.stderr[-100:],rn.stderr[-100:])); continue
        # compare group by group: split outputs by group header
        def groups_of(path):
            out={}; cur=None
            for line in open(path):
                if line.startswith('# group'):
                    p=line.split(); cur=p[2]; out[cur]={'info':line.strip(),'rows':[]}
                elif line.strip():
                    out[cur]['rows'].append(line.strip())
            return out
        a=groups_of(S+'o_'+m+'.txt')
        # note: outputs overwritten each run; need per-binary files
    return bad

def compare_file(fa, fb, csvfn, dim, methods=('ward',)):
    pass

def one(name, groups, dim, methods=('ward',)):
    fn=S+'tcase.csv'
    with open(fn,'w') as f:
        for gid, pts in groups:
            for p in pts:
                f.write(gid+','+','.join(repr(float(x)) for x in p)+'\n')
    okall=True
    for m in methods:
        rb=subprocess.run([BASE,m,fn,S+'ob.txt'],capture_output=True,text=True)
        rn=subprocess.run([NEW,m,fn,S+'on.txt'],capture_output=True,text=True)
        if rb.returncode or rn.returncode:
            print(f'{name} [{m}] rc {rb.returncode}/{rn.returncode}'); okall=False; continue
        # split by group
        def split(path):
            d={}; cur=None
            for line in open(path):
                if line.startswith('# group'):
                    cur=line.strip(); d[cur]=[]
                elif line.strip() and cur is not None:
                    d[cur].append(line)
            return d
        A=split(S+'ob.txt'); B=split(S+'on.txt')
        if list(A.keys())!=list(B.keys()):
            print(f'{name} [{m}] headers differ'); okall=False; continue
        for h in A:
            # save per-group temp files
            open(S+'ga.txt','w').write(''.join(A[h]))
            open(S+'gb2.txt','w').write(''.join(B[h]))
            gid=h.split()[2]; n=int(h.split()[3].split('=')[1])
            if 'error=non-finite' in h:
                if A[h]!=B[h]: print(f'{name} [{m}] nan rows differ'); okall=False
                continue
            if n<2:
                if A[h]!=B[h]: print(f'{name} [{m}] tiny rows differ'); okall=False
                continue
            # need matching csv subset; write it
            gfn=S+'gsub.csv'
            with open(gfn,'w') as f:
                for g,p in groups:
                    if g==gid:
                        for q in p: f.write(g+','+','.join(repr(float(x)) for x in q)+'\n')
            res=cmp2.compare(S+'ga.txt',S+'gb2.txt',gfn,dim)
            if res: print(f'{name} [{m}] {res}'); okall=False
    if okall: print(f'{name} OK ({len(groups)} groups, dim {dim})')
    return okall

random.seed(123)
cases=[]
# 1-2 point groups
one('tiny', [('a',[(0.,0.)]), ('b',[(1.,2.)]), ('c',[(0.,0.),(3.,4.)])], 2)
# NaN group
one('nan', [('ok',[(0.,0.),(1.,1.),(2.,0.)]), ('bad',[(0.,0.),(float('nan'),1.),(2.,0.)])], 2)
# random small many groups, dims 2..4, n 3..40
for trial in range(30):
    dim=random.choice([2,3,4])
    ng=random.randint(1,4)
    groups=[]
    for gi in range(ng):
        n=random.randint(2,40)
        pts=[tuple(random.gauss(0,1) for _ in range(dim)) for _ in range(n)]
        groups.append((f'g{gi}',pts))
    cases.append((f'rand{trial}_d{dim}',groups,dim))
# strip
groups=[('s',[(i*0.01+random.gauss(0,1e-9), random.gauss(0,1e-9)) for i in range(500)])]
cases.append(('strip',groups,2))
# 3d elevation
groups=[('e',[(i*0.01, random.gauss(0,1e-9), 100+0.001*i) for i in range(500)])]
cases.append(('strip3d',groups,3))
# duplicates
base=[(random.uniform(0,50),random.uniform(0,50)) for _ in range(50)]
groups=[('d',[base[random.randrange(50)] for _ in range(800)])]
cases.append(('dups',groups,2))
# all identical
cases.append(('same',[('x',[(3.5,4.5)]*300)],2))
# collinear with ties
cases.append(('line',[('l',[(float(i),0.0) for i in range(60)])],2))
# grid
cases.append(('grid',[('gr',[(float(i),float(j)) for i in range(8) for j in range(8)])],2))
# mixed: duplicates + random
groups=[('m',[(random.choice([(0.,0.),(1.,1.)]) if random.random()<0.3 else (random.gauss(5,2),random.gauss(5,2))) for _ in range(400)])]
cases.append(('mixeddup',groups,2))

allok=True
for name,groups,dim in cases:
    if not one(name,groups,dim):
        allok=False
print('ALL OK' if allok else 'FAILURES')
