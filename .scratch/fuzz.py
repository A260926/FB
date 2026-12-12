import subprocess, random, sys, os, math
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
B='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/cpp/'
sys.path.insert(0,S); import cmp2

def rows(fn):
    return [l.strip() for l in open(fn) if l.strip() and not l.startswith('#')]

def case(pts, dim):
    fn=S+'fz.csv'
    with open(fn,'w') as f:
        for p in pts:
            f.write('g,'+','.join(repr(float(x)) for x in p)+'\n')
    rb=subprocess.run([S+'base_cpp/fc_batch','ward',fn,S+'fzb.txt'],capture_output=True)
    rn=subprocess.run([B+'fc_batch','ward',fn,S+'fzn.txt'],capture_output=True)
    if rb.returncode or rn.returncode:
        return f'rc {rb.returncode}/{rn.returncode} {rb.stderr[-80:]} {rn.stderr[-80:]}'
    return cmp2.compare(S+'fzb.txt',S+'fzn.txt',fn,dim)

random.seed(2024)
fails=0; total=0
for trial in range(120):
    dim=random.choice([2,2,3,3,4])
    n=random.randint(300,1500)
    mode=random.choice(['gauss','strip','dup','grid','mixed','quant','cluster'])
    pts=[]
    if mode=='gauss':
        pts=[tuple(random.gauss(0,10) for _ in range(dim)) for _ in range(n)]
    elif mode=='strip':
        for i in range(n):
            v=[i*0.01+random.gauss(0,1e-6)]
            v+= [random.gauss(0,1e-6) for _ in range(dim-1)]
            if dim>=3: v[-1]+=100
            pts.append(tuple(v))
    elif mode=='dup':
        base=[tuple(random.uniform(0,100) for _ in range(dim)) for _ in range(max(1,n//20))]
        pts=[base[random.randrange(len(base))] for _ in range(n)]
    elif mode=='grid':
        side=int(round(n**0.5))
        pts=[tuple(float(i if k==0 else j) for k in range(dim)) for i in range(side) for j in range(side)]
    elif mode=='mixed':
        base=[tuple(random.uniform(0,100) for _ in range(dim)) for _ in range(10)]
        for _ in range(n):
            if random.random()<0.4: pts.append(random.choice(base))
            else: pts.append(tuple(random.gauss(50,15) for _ in range(dim)))
    elif mode=='quant':
        pts=[tuple(round(random.uniform(0,20),1) for _ in range(dim)) for _ in range(n)]
    else:
        centres=[tuple(random.uniform(0,1000) for _ in range(dim)) for _ in range(5)]
        for _ in range(n):
            c=random.choice(centres)
            pts.append(tuple(c[k]+random.gauss(0,2) for k in range(dim)))
    total+=1
    r=case(pts,dim)
    if r is not None:
        fails+=1
        print(f'FAIL trial {trial} dim {dim} n {len(pts)} mode {mode}: {r}')
        if fails>10: break
print(f'{total-fails}/{total} random cases OK')
