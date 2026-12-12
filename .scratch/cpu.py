import subprocess, os, time, resource, sys
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
B='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/cpp/'

def cpu(bin, fn, out):
    # use resource: run in child, capture rusage (user cpu)
    pid=os.fork()
    if pid==0:
        fd=os.open(out,os.O_WRONLY|os.O_CREAT|os.O_TRUNC,0o644)
        os.dup2(fd,1); os.dup2(os.open(os.devnull,os.O_WRONLY),2)
        os.execv(bin,[bin,'ward',fn,out])
    _,st,ru=os.wait4(pid,0)
    return ru.ru_utime

for n in (20000,40000,100000,200000):
    with open(S+'cpu.csv','w') as f:
        subprocess.run([B+'fc_gen',str(n),'2','42','t'],stdout=f,check=True)
    tb=min(cpu(S+'base_cpp/fc_batch',S+'cpu.csv',S+'c1.txt') for _ in range(3))
    tn=min(cpu(B+'fc_batch',S+'cpu.csv',S+'c2.txt') for _ in range(3))
    print(f'n={n} base={tb:.3f}s new={tn:.3f}s speedup={tb/tn:.1f}x')
