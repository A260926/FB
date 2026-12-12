import subprocess, time
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
for n in (3000,3100,3200,3300,3400,3500):
    with open(S+'pp.csv','w') as f:
        subprocess.run([S+'../cpp/fc_gen',str(n),'2','42','t'],stdout=f,check=True)
    t=time.time()
    try:
        r=subprocess.run([S+'wardfast5',S+'pp.csv','2',S+'oo.txt'],capture_output=True,text=True,timeout=20)
        print(n, r.returncode, round(time.time()-t,2), r.stderr.strip()[:100])
    except subprocess.TimeoutExpired:
        print(n,'TIMEOUT', round(time.time()-t,1))
