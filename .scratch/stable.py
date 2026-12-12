import subprocess, time, os, sys
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
B='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/cpp/'
def best(bin, fn, out, reps=3):
    ts=[]
    for _ in range(reps):
        t=time.time(); subprocess.run([bin,'ward',fn,out],capture_output=True); ts.append(time.time()-t)
    return min(ts)
for n in (20000,100000,200000):
    for d in (2,3):
        with open(S+'st%d_%d.csv'%(n,d),'w') as f:
            subprocess.run([B+'fc_gen',str(n),str(d),'42','t'],stdout=f,check=True)
        fn=S+'st%d_%d.csv'%(n,d)
        tb=best(S+'base_cpp/fc_batch',fn,S+'sbo.txt')
        tn=best(B+'fc_batch',fn,S+'sno.txt')
        print(f'n={n} d={d} base={tb:.2f}s new={tn:.3f}s speedup={tb/tn:.1f}x')
