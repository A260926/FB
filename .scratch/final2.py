import os, subprocess, sys, math, random
W='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
B='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/'
sys.path.insert(0,W); import cmp2

def cpu(bin, method, fn, out):
    pid=os.fork()
    if pid==0:
        os.dup2(os.open(out,os.O_WRONLY|os.O_CREAT|os.O_TRUNC,0o644),1)
        os.dup2(os.open(os.devnull,os.O_WRONLY),2)
        os.execv(bin,[bin,method,fn,out])
    _,st,ru=os.wait4(pid,0); return ru.ru_utime, ru.ru_maxrss/1024.0/1024.0

def measure(name, dim, fn, n):
    tb,rb=cpu(W+'base_cpp/fc_batch','ward',fn,W+'mb.txt')
    tn,rn=cpu(B+'cpp/fc_batch','ward',fn,W+'mn.txt')
    r=cmp2.compare(W+'mb.txt',W+'mn.txt',fn,dim)
    print(f'{name:24s} d={dim} n={n:>7d}  base={tb:8.2f}s new={tn:7.3f}s  x{tb/tn:6.1f}  mem +{rn-rb:5.1f}MiB  {"OK" if r is None else r}')

random.seed(9)
# realistic duplicate piles: 10k distinct random positions, each repeated 20x
n=200000
base=[(random.uniform(0,1000),random.uniform(0,1000)) for _ in range(10000)]
with open(W+'duppile.csv','w') as f:
    for k in range(20):
        for p in base:
            f.write('g,'+repr(p[0])+','+repr(p[1])+'\n')
measure('dup-piles-2d',2,W+'duppile.csv',n)

# 3D duplicate piles
base3=[(random.uniform(0,1000),random.uniform(0,1000),random.uniform(0,50)) for _ in range(10000)]
with open(W+'duppile3.csv','w') as f:
    for k in range(20):
        for p in base3:
            f.write('g,'+repr(p[0])+','+repr(p[1])+','+repr(p[2])+'\n')
measure('dup-piles-3d',3,W+'duppile3.csv',n)
