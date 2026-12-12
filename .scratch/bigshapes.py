import subprocess, os, sys, math, random
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
B='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/cpp/'
sys.path.insert(0,S); import cmp2

random.seed(99)
def gen(name, dim, n, fn):
    with open(fn,'w') as f:
        for i in range(n):
            p=fn_(i,dim)
            f.write('g,'+','.join(repr(float(x)) for x in p)+'\n')

def run(name, dim, n, genfn):
    fn=S+'big.csv'
    with open(fn,'w') as f:
        for i in range(n):
            p=genfn(i)
            f.write('g,'+','.join(repr(float(x)) for x in p)+'\n')
    rb=subprocess.run([S+'base_cpp/fc_batch','ward',fn,S+'big_b.txt'],capture_output=True)
    rn=subprocess.run([B+'fc_batch','ward',fn,S+'big_n.txt'],capture_output=True)
    if rb.returncode or rn.returncode:
        print(name,'RC',rb.returncode,rn.returncode); return
    r=cmp2.compare(S+'big_b.txt',S+'big_n.txt',fn,dim)
    print(name, 'OK' if r is None else r)

# realistic strips, tiles, duplicates at 200k
run('road-strip-200k',2,200000, lambda i:(i*0.005+random.gauss(0,1e-4), 40*math.sin(i*0.0005)))
run('elev-tile-200k',3,200000, lambda i:(random.uniform(0,2000),random.uniform(0,2000),200+10*math.sin(i)))
run('dupes-100k',2,100000, lambda i:((i%700)*0.5,(i%700)*0.25))
run('lattice-jitter-100k',2,100000, lambda i:(i%320 + random.gauss(0,1e-7), i//320 + random.gauss(0,1e-7)))
run('blob-200k-3d',3,200000, lambda i:(random.gauss((i%30)*50,3),random.gauss((i%7)*40,2),random.gauss(0,1)))
