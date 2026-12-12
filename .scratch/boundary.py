import random, subprocess, sys
W='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
B='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/'
sys.path.insert(0,W); import cmp2
random.seed(77)
def rows(f):
    return [l.strip() for l in open(f) if l.strip() and not l.startswith('#')]
for n in (255,256,257,300):
    with open(W+'bnd.csv','w') as f:
        for i in range(n):
            f.write(f'g,{random.gauss(0,10)!r},{random.gauss(0,10)!r}\n')
    subprocess.run([W+'base_cpp/fc_batch','ward',W+'bnd.csv',W+'b1.txt'],capture_output=True)
    subprocess.run([B+'cpp/fc_batch','ward',W+'bnd.csv',W+'b2.txt'],capture_output=True)
    a=rows(W+'b1.txt'); b=rows(W+'b2.txt')
    # compare heights within 1e-9 and partitions
    ok=(len(a)==len(b))
    if ok:
        pr=cmp2.compare(W+'b1.txt',W+'b2.txt',W+'bnd.csv',2)
        print(f'n={n}:', 'OK' if pr is None else pr)
    else:
        print(f'n={n}: row count {len(a)} vs {len(b)}')
