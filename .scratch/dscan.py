import subprocess
W='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
def run(pts):
    with open(W+'dc.csv','w') as f:
        for p in pts: f.write('g,%.17g,%.17g\n'%(p[0],p[1]))
    subprocess.run([W+'base_cpp/fc_batch','ward',W+'dc.csv',W+'dcb.txt'],capture_output=True)
    out=[]
    for l in open(W+'dcb.txt'):
        if l.startswith('#') or not l.strip(): continue
        a=l.split(); out.append((int(float(a[0])),int(float(a[1])),float(a[2]),int(float(a[3]))))
    return out

# n identical + m far away, vary n
for n in range(2,13):
    pts=[(5.0,7.0)]*n+[(100.0,100.0)]
    rows=run(pts)
    tiny=[(h,s) for (a,b,h,s) in rows if h<=1e-9]
    print(f'n={n}: tiny heights {tiny}')
