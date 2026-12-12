import subprocess
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
rows=[l.split() for l in open(S+'allid_base.txt') if not l.startswith('#')]
for r in rows[:12]: print(r)
print()
# grid3x3 sequence with labels
rows=[l.split() for l in open(S+'tb.txt') if not l.startswith('#')]
for r in rows[:8]: print(r)
