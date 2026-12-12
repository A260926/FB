import math
# Simulate the reference's centroid update for k identical points with value v,
# merged one by one, each time updating the survivor's coordinate in place:
#   Pj = (Pi*mi + Pj*mj)/(mi+mj)
# where the merged pair is (a fresh singleton, the growing group) and the
# larger row index survives. We just want to see what the resulting coordinate
# is when k identical values are combined in some chain order, and whether the
# later "distance zero" merge height is ~1e-12 as observed.
def chain(v0, k):
    # start: group mass 1, coord v0; merge singletons one at a time
    c=v0; m=1.0; vals=[v0]
    for t in range(2,k+1):
        # merge singleton value v0 (mass 1) into group (mass m): Pj of survivor
        c=(v0*1.0 + c*m)/(1.0+m)
        m=m+1.0
        vals.append(c)
    return c, vals
c,vals=chain(123.456789, 20)
print('final coord',repr(c))
print('diff from v0', c-123.456789)
# The height reported when two coincident groups merge is sqrt(2*d) with
# d = |cA-cB|^2 * mA*mB/(mA+mB). If both groups share the SAME final coord,
# difference is exactly 0. The reference showed ~1e-12, meaning the two groups
# had slightly different accumulated coords (different chain shapes).
# Two different chains for the same multiset:
c1,_=chain(123.456789,20)
# alternate: merge pairs first (balanced) then combine
def balanced(v,k):
    # simple: repeatedly pairwise-average equal-mass groups
    groups=[(v,1.0)]
    while len(groups)<k:
        new=[]
        i=0
        while i<len(groups):
            if i+1<len(groups) and groups[i][1]==groups[i+1][1]:
                a=groups[i]; b=groups[i+1]
                c=(a[0]*a[1]+b[0]*b[1])/(a[1]+b[1]); m=a[1]+b[1]
                new.append((c,m)); i+=2
            else:
                new.append(groups[i]); i+=1
        groups=new
    return groups
print(balanced(123.456789,20))
