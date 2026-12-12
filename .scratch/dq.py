import subprocess, itertools, math
W='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
B='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/'
def run(pts):
    with open(W+'dq.csv','w') as f:
        for p in pts: f.write('g,%.17g,%.17g\n'%(p[0],p[1]))
    subprocess.run([W+'base_cpp/fc_batch','ward',W+'dq.csv',W+'dqb.txt'],capture_output=True)
    out=[]
    for l in open(W+'dqb.txt'):
        if l.startswith('#') or not l.strip(): continue
        a=l.split(); out.append((int(float(a[0])),int(float(a[1])),float(a[2]),int(float(a[3]))))
    return out
# few identical points only (no far point) to see pure duplicate chain, n=2..8
for n in range(2,9):
    rows=run([(5.0,7.0)]*n)
    print('n=%d'%n, rows)
