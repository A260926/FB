import subprocess, os, sys
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
B='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/cpp/'
def cpu(bin,fn,out):
    pid=os.fork()
    if pid==0:
        os.dup2(os.open(out,os.O_WRONLY|os.O_CREAT|os.O_TRUNC,0o644),1)
        os.dup2(os.open(os.devnull,os.O_WRONLY),2)
        os.execv(bin,[bin,'ward',fn,out])
    _,st,ru=os.wait4(pid,0); return ru.ru_utime
subprocess.run([B+'fc_gen','40000','40','42','t'],stdout=open(S+'hd40.csv','w'),check=True)
bs=[]; ns=[]
for rep in range(5):
    bs.append(cpu(S+'base_cpp/fc_batch',S+'hd40.csv',S+'h1.txt'))
    ns.append(cpu(B+'fc_batch',S+'hd40.csv',S+'h2.txt'))
print('base',[round(x,2) for x in bs])
print('new ',[round(x,2) for x in ns])
print('min base',round(min(bs),2),'min new',round(min(ns),2),'ratio',round(min(ns)/min(bs),3))
