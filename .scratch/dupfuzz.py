import sys, os, random, math, subprocess
W='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
B='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/'
sys.path.insert(0,W); import cmp2

def rows(fn):
    return [l.strip() for l in open(fn) if l.strip() and not l.startswith('#')]

random.seed(31)
fails=0; total=0
for trial in range(60):
    dim=random.choice([2,2,3])
    n=random.randint(400,3000)
    mode=random.choice(['duppile','dupmix','allid','strip','gauss','quant'])
    pts=[]
    if mode=='duppile':
        k=max(1,n//random.choice([3,5,10,20]))
        base=[tuple(random.uniform(0,1000) for _ in range(dim)) for _ in range(k)]
        pts=[base[random.randrange(k)] for _ in range(n)]
    elif mode=='dupmix':
        k=max(1,n//8)
        base=[tuple(random.uniform(0,1000) for _ in range(dim)) for _ in range(k)]
        for _ in range(n):
            if random.random()<0.6: pts.append(base[random.randrange(k)])
            else: pts.append(tuple(random.gauss(500,50) for _ in range(dim)))
    elif mode=='allid':
        pts=[tuple(random.uniform(0,10) for _ in range(dim))]*n
    elif mode=='strip':
        pts=[tuple((i*0.01+random.gauss(0,1e-6)) if k==0 else random.gauss(0,1e-6) for k in range(dim)) for i in range(n)]
    elif mode=='gauss':
        pts=[tuple(random.gauss(0,50) for _ in range(dim)) for _ in range(n)]
    else:
        pts=[tuple(round(random.uniform(0,30),1) for _ in range(dim)) for _ in range(n)]
    fn=W+'vs.csv'
    with open(fn,'w') as f:
        for p in pts: f.write('g,'+','.join(repr(float(x)) for x in p)+'\n')
    rb=subprocess.run([W+'base_cpp/fc_batch','ward',fn,W+'vsb.txt'],capture_output=True)
    rn=subprocess.run([B+'cpp/fc_batch','ward',fn,W+'vsn.txt'],capture_output=True)
    total+=1
    if rb.returncode or rn.returncode:
        fails+=1; print('RC fail',trial,mode,rb.returncode,rn.returncode); continue
    r=cmp2.compare(W+'vsb.txt',W+'vsn.txt',fn,dim)
    if r is not None:
        fails+=1; print(f'FAIL {trial} {mode} dim={dim} n={n}: {r}')
        if fails>8: break
print(f'{total-fails}/{total} pass')
