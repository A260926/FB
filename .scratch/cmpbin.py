import os
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
def cpu(bin,fn,out):
    pid=os.fork()
    if pid==0:
        os.dup2(os.open(out,os.O_WRONLY|os.O_CREAT|os.O_TRUNC,0o644),1)
        os.dup2(os.open(os.devnull,os.O_WRONLY),2)
        os.execv(bin,[bin,'ward',fn,out])
    _,st,ru=os.wait4(pid,0); return ru.ru_utime
for name in ('fc_batch','fc_batch_A'):
    ts=[cpu(S+'base_cpp/'+name,S+'hd40.csv',S+'hz.txt') for _ in range(3)]
    print(name,[round(t,2) for t in ts])
