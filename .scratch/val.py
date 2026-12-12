import sys
sys.path.insert(0,'/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch')
from cmp import read_linkage
rows=read_linkage(sys.argv[1])
n=int(sys.argv[2])
seen=set(range(n))
for t,(a,b,h,s) in enumerate(rows):
    seen.add(n+t)
    for c in (int(a),int(b)):
        if c not in seen:
            print("bad forward ref",c,"row",t); sys.exit(1)
    if not (a<b): print("order",t,a,b); sys.exit(1)
print("ok",len(rows))
