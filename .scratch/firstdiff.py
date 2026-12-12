import sys
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
def read_linkage(fn):
    rows=[]
    with open(fn) as f:
        for line in f:
            line=line.strip()
            if not line or line.startswith('#'): continue
            p=line.split()
            rows.append((int(float(p[0])),int(float(p[1])),float(p[2]),float(p[3])))
    return rows
def partitions(rows,n):
    m={}; out=[]
    for t,(a,b,h,s) in enumerate(rows):
        sa=m.get(a,frozenset([a]))|m.get(b,frozenset([b]))
        m[n+t]=sa; out.append(sa)
    return out
n=int(sys.argv[3])
ra=read_linkage(S+sys.argv[1])
rb=read_linkage(S+sys.argv[2])
pa=partitions(ra,n); pb=partitions(rb,n)
for t in range(n-1):
    if pa[t]!=pb[t]:
        print("first diff",t)
        for k in range(max(0,t-5),t+1):
            print(k, "A", ra[k], "B", rb[k])
        print("A part", sorted(pa[t]), "B part", sorted(pb[t]))
        break
else:
    print("no partition diff")
