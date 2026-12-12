import sys
W='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
sys.path.insert(0,W); import cmp2
pts=cmp2.read_csv(W+'bigdup.csv',2); cls=cmp2.canon_classes(pts); n=len(pts)
ra=cmp2.read_rows(W+'bd_b.txt'); rb=cmp2.read_rows(W+'bd_n.txt')
ca=cmp2.cluster_sets(ra,n,cls); cb=cmp2.cluster_sets(rb,n,cls)
first=None
for t in range(n-1):
    sa,ha,za=ca[t]; sb,hb,zb=cb[t]
    if ha<=1e-12 and hb<=1e-12: continue
    if sa!=sb:
        first=(t,sa,hb,sb,ha); break
t,sa,ha,sb,hb=first
print('first positive partition mismatch at merge',t)
print(' base: sizes set',len(sa),'height',ha)
print(' new : sizes set',len(sb),'height',hb)
print(' base rows near t:')
for k in range(max(0,t-3),t+2): print('  ',k,ra[k], (len(ca[k][0]),ca[k][1]))
print(' new rows near t:')
for k in range(max(0,t-3),t+2): print('  ',k,rb[k], (len(cb[k][0]),cb[k][1]))
