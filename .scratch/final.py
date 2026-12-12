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

def measure(name, dim, genfn, n):
    fn=W+'meas.csv'
    with open(fn,'w') as f:
        for i in range(n):
            f.write('g,'+','.join(repr(float(x)) for x in genfn(i))+'\n')
    tb,rb=cpu(W+'base_cpp/fc_batch','ward',fn,W+'mb.txt')
    tn,rn=cpu(B+'cpp/fc_batch','ward',fn,W+'mn.txt')
    r=cmp2.compare(W+'mb.txt',W+'mn.txt',fn,dim)
    print(f'{name:22s} d={dim} n={n:>7d}  base={tb:8.2f}s new={tn:7.3f}s  x{tb/tn:6.1f}  mem +{rn-rb:5.1f}MiB  {"OK" if r is None else r}')

random.seed(3)
measure('random-2d',2, lambda i:(random.gauss(0,100),random.gauss(0,100)),200000)
measure('random-3d',3, lambda i:(random.gauss(0,100),random.gauss(0,100),random.gauss(0,100)),200000)
measure('road-strip-2d',2, lambda i:(i*0.005+random.gauss(0,1e-4),40*math.sin(i*0.0005)),200000)
measure('elev-tile-3d',3, lambda i:(random.uniform(0,2000),random.uniform(0,2000),200+10*math.sin(i)),200000)
measure('duplicates-2d',2, lambda i:((i%900)*0.5,(i%900)*0.25),200000)
