import os, subprocess
W='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
B='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/'
def cpu(bin,fn,out):
    pid=os.fork()
    if pid==0:
        os.dup2(os.open(out,os.O_WRONLY|os.O_CREAT|os.O_TRUNC,0o644),1)
        os.dup2(os.open(os.devnull,os.O_WRONLY),2)
        os.execv(bin,[bin,'ward',fn,out])
    _,st,ru=os.wait4(pid,0); return ru.ru_utime
for n in (30000,60000):
    with open(W+'hi.csv','w') as f:
        subprocess.run([B+'cpp/fc_gen',str(n),'40','42','t'],stdout=f,check=True)
    tb=min(cpu(W+'base_cpp/fc_batch',W+'hi.csv',W+'h1.txt') for _ in range(2))
    tn=min(cpu(B+'cpp/fc_batch',W+'hi.csv',W+'h2.txt') for _ in range(2))
    print(f'40-D n={n}: base={tb:.2f}s new={tn:.2f}s ratio={tn/tb:.3f} (limit 1.10)')
