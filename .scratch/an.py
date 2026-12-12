W='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
mb=[l.split() for l in open(W+'mb.txt') if not l.startswith('#') and l.strip()]
mn=[l.split() for l in open(W+'mn.txt') if not l.startswith('#') and l.strip()]
# Summarize: for each row, base height and new height; find rows where base height is "tiny" (<=1e-9)
tiny=0; bigdiff=0; exact=0
for t,(a,b) in enumerate(zip(mb,mn)):
    hb=float(a[2]); hn=float(b[2])
    if hb<=1e-9:
        tiny+=1
        if abs(hb-hn) > 1e-9*max(1e-300,abs(hb)) and not (hb==0.0 and hn==0.0):
            bigdiff+=1
    else:
        if a!=b: exact+=1
print('rows',len(mb),'tiny-base rows',tiny)
# how many non-tiny rows differ (labels/heights)?
nb=0
for t,(a,b) in enumerate(zip(mb,mn)):
    if float(a[2])>1e-9 and a!=b:
        nb+=1
print('non-tiny rows differing in text:',nb)
# max height diff among non-tiny
mx=0
for a,b in zip(mb,mn):
    ha=float(a[2]); hb=float(b[2])
    if ha>1e-9 or hb>1e-9:
        mx=max(mx,abs(ha-hb)/max(abs(ha),abs(hb),1e-300))
print('max rel diff among positive-height rows:',mx)
# distribution of tiny base heights
import collections
c=collections.Counter()
for a in mb:
    ha=float(a[2])
    if ha<=1e-9: c[round(ha,15)]+=1
print('sample tiny heights:',list(c.items())[:5])
