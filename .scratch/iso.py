import subprocess, os
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
B='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/'
def cpu(bin,fn,out):
    pid=os.fork()
    if pid==0:
        os.dup2(os.open(out,os.O_WRONLY|os.O_CREAT|os.O_TRUNC,0o644),1)
        os.dup2(os.open(os.devnull,os.O_WRONLY),2)
        os.execv(bin,[bin,'ward',fn,out])
    _,st,ru=os.wait4(pid,0); return ru.ru_utime
for name,bin in [('base',B+'.scratch/base_cpp/fc_batch'),('new',B+'cpp/fc_batch')]:
    ts=[cpu(bin,S+'hd40.csv',S+'hx.txt') for _ in range(4)]
    print(name,[round(t,2) for t in ts],'min',round(min(ts),2))
