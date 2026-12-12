import subprocess, os, re
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
B='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/'
def cpu(bin,fn,out):
    pid=os.fork()
    if pid==0:
        os.dup2(os.open(out,os.O_WRONLY|os.O_CREAT|os.O_TRUNC,0o644),1)
        os.dup2(os.open(os.devnull,os.O_WRONLY),2)
        os.execv(bin,[bin,'ward',fn,out])
    _,st,ru=os.wait4(pid,0); return ru.ru_utime
# Build variant A: original linkage_vector with ward_fast include/dispatch removed
src=open(B+'cpp/linkage_vector.hpp').read()
a=src.replace('#include "ward_fast.hpp"\n','').replace('''
  if (method==VM_WARD && ward_fast(X, N, dim, Z))
    return;
''','')
open(S+'lv_noinclude.hpp','w').write(a)
os.makedirs(S+'varA',exist_ok=True)
os.makedirs(S+'varA/src',exist_ok=True)
open(S+'varA/linkage_vector.hpp','w').write(a)
open(S+'varA/src/fastcluster.cpp','w').write(open(B+'src/fastcluster.cpp').read())
for name,hdr in [('A',S+'varA/linkage_vector.hpp')]:
    pass
subprocess.run(['clang++','-O2','-std=c++11','-I'+S+'varA','-o',S+'varA/fc_batch',B+'cpp/fc_batch.cpp'],capture_output=True)
ts=[cpu(S+'varA/fc_batch',S+'hd40.csv',S+'hy.txt') for _ in range(3)]
print('variant A (no include/dispatch):',[round(t,2) for t in ts])
