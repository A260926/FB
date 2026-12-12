import sys
S='/Volumes/UserFBWorkspace/questions/FSEE79F4034F31U70476/attempts/20261211T173654698203Z/repo/.scratch/'
a=[l.strip() for l in open(sys.argv[1]) if not l.startswith('#') and l.strip()]
b=[l.strip() for l in open(sys.argv[2]) if not l.startswith('#') and l.strip()]
print('rows',len(a),len(b))
bad=0
for t,(x,y) in enumerate(zip(a,b)):
    px=x.split(); py=y.split()
    # compare labels as integers via float
    if int(float(px[0]))!=int(float(py[0])) or int(float(px[1]))!=int(float(py[1])):
        print('label diff at',t,px[:2],py[:2]); bad+=1
    elif abs(float(px[2])-float(py[2]))>1e-9*max(abs(float(px[2])),abs(float(py[2])),1e-300):
        print('height diff at',t,px[2],py[2]); bad+=1
    elif int(float(px[3]))!=int(float(py[3])):
        print('size diff at',t,px[3],py[3]); bad+=1
    if bad>8: break
print('mismatches:',bad)
