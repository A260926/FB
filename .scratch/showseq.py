import subprocess, itertools, math
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'

def run_baseline(pts):
    with open(S+'t.csv','w') as f:
        for p in pts:
            f.write('g,'+','.join(repr(float(x)) for x in p)+'\n')
    subprocess.run([S+'../cpp/fc_batch','ward',S+'t.csv',S+'tb.txt'],capture_output=True)
    rows=[]
    for line in open(S+'tb.txt'):
        if line.startswith('#') or not line.strip(): continue
        a=line.split()
        rows.append((int(float(a[0])),int(float(a[1])),float(a[2]),float(a[3])))
    return rows

def show(name,pts):
    rows=run_baseline(pts)
    print(name)
    for r in rows: print('   ',r)
    print()

show('line5',[(float(i),0.0) for i in range(5)])
show('line6',[(float(i),0.0) for i in range(6)])
show('grid3x3',[(float(i),float(j)) for i in range(3) for j in range(3)])
show('sq',[(0.,0.),(1.,0.),(0.,1.),(1.,1.)])
show('two pairs',[(0.,0.),(1.,0.),(0.,2.),(1.,2.)])
