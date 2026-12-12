import math
rows=[]
with open('/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/small.csv') as f:
    for l in f:
        p=l.strip().split(',')
        if len(p)<3: continue
        rows.append((float(p[1]),float(p[2])))
n=len(rows)
def d2(i,j): return sum((rows[i][k]-rows[j][k])**2 for k in range(2))
# NN of 0
best=min(range(1,n),key=lambda j:d2(0,j))
print('n',n,'nn(0)=',best,math.sqrt(d2(0,best)))
# global min pair
mn=(1e300,None)
for i in range(n):
    for j in range(i+1,n):
        v=d2(i,j)
        if v<mn[0]: mn=(v,(i,j))
print('global min',mn[1],math.sqrt(mn[0]))
# is 23 NN of 0?
print('d(0,23)=',math.sqrt(d2(0,23)))
