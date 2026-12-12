import subprocess, sys
W='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
B='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/'
sys.path.insert(0,W); import cmp2
import random
random.seed(5)
# 200k points: 1000 distinct, each x200 copies. Extreme chain.
with open(W+'bigdup.csv','w') as f:
    base=[(random.uniform(0,1000),random.uniform(0,1000)) for _ in range(1000)]
    for k in range(200):
        for p in base: f.write('g,%r,%r\n'%(p[0],p[1]))
subprocess.run([W+'base_cpp/fc_batch','ward',W+'bigdup.csv',W+'bd_b.txt'],capture_output=True)
subprocess.run([B+'cpp/fc_batch','ward',W+'bigdup.csv',W+'bd_n.txt'],capture_output=True)
print('cmp:',cmp2.compare(W+'bd_b.txt',W+'bd_n.txt',W+'bigdup.csv',2))
# quantify the differing rows
mb=[l.split() for l in open(W+'bd_b.txt') if not l.startswith('#') and l.strip()]
mn=[l.split() for l in open(W+'bd_n.txt') if not l.startswith('#') and l.strip()]
diff=[(float(a[2]),float(b[2])) for a,b in zip(mb,mn) if a!=b]
print('text-differing rows',len(diff),'max base height among them',max(d[0] for d in diff) if diff else 0)
