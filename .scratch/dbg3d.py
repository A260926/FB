import random, math, subprocess, sys
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
random.seed(7)
n=4000
pts=[(t*0.01, random.gauss(0,1e-9), 100+0.001*t) for t in range(n)]
with open(S+'strip3d.csv','w') as f:
    for p in pts:
        f.write('g,'+','.join(repr(x) for x in p)+'\n')
def d2(i,j):
    return sum((pts[i][k]-pts[j][k])**2 for k in range(3))
mn=(1e300,None)
for i in range(n):
    for j in range(i+1,n):
        v=d2(i,j)
        if v<mn[0]: mn=(v,(i,j))
print('true global min',mn[1],math.sqrt(mn[0]))
subprocess.run([S+'../cpp/fc_batch','ward',S+'strip3d.csv',S+'sb3.txt'],capture_output=True)
subprocess.run([S+'v9',S+'strip3d.csv','3',S+'sm3.txt'],capture_output=True)
print('baseline row0:',open(S+'sb3.txt').readlines()[1].strip())
print('mine row0:',open(S+'sm3.txt').readlines()[0].strip())
# second row heights
print('baseline heights first 6:',[l.split()[2] for l in open(S+'sb3.txt').readlines()[1:7]])
print('mine heights first 6:',[l.split()[2] for l in open(S+'sm3.txt').readlines()[0:6]])
