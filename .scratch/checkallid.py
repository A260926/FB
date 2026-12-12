import subprocess
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
with open(S+'allid.csv','w') as f:
    for i in range(1000): f.write('g,3.5,4.5\n')
subprocess.run([S+'../cpp/fc_batch','ward',S+'allid.csv',S+'allid_base.txt'],capture_output=True)
rows=[l.split() for l in open(S+'allid_base.txt') if not l.startswith('#')]
sizes=[int(float(r[3])) for r in rows]
print('n rows',len(rows))
print('first 15 sizes',sizes[:15])
print('last 5',sizes[-5:])
print('monotone?', all(sizes[i]<=sizes[i+1] for i in range(len(sizes)-1)))
