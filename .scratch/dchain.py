import subprocess
W='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
B='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/'
# 5 identical points + 1 distinct far point
pts=[(5.0,7.0)]*5+[(100.0,100.0)]
with open(W+'d5.csv','w') as f:
    for p in pts: f.write('g,%.17g,%.17g\n'%(p[0],p[1]))
subprocess.run([W+'base_cpp/fc_batch','ward',W+'d5.csv',W+'d5b.txt'],capture_output=True)
for l in open(W+'d5b.txt'):
    if l.startswith('#'): print(l.strip()); continue
    a=l.split(); print(a)
