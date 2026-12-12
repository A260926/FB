# Minimal numpy shim implementing only what Examples/validation/field_stats.py uses.
import math
def zeros(shape):
    n=1
    for s in shape: n*=s
    return _Arr(list(shape),[0.0]*n)
def loadtxt(path, ndmin=1, **kw):
    rows=[]
    for line in open(path):
        p=line.split()
        if p: rows.append([float(x) for x in p])
    return _Arr([len(rows),len(rows[0]) if rows else 0], [v for r in rows for v in r])
class _Arr:
    def __init__(self, shape, data):
        self.shape=tuple(shape); self.data=data
    def _idx(self, key):
        # key: tuple of ints or slices
        if not isinstance(key, tuple): key=(key,)
        dims=self.shape
        ranges=[]
        for d,k in zip(dims,key):
            if isinstance(k,slice):
                ranges.append(list(range(*k.indices(d))))
            else:
                ranges.append([k])
        flat=0; stride=1
        strides=[]
        for d in reversed(dims):
            strides.append(stride); stride*=d
        strides=list(reversed(strides))
        for comb in _prod(ranges):
            f=sum(c*s for c,s in zip(comb,strides))
            yield f, comb
    def _set(self,key,val):
        for f,_ in self._idx(key):
            self.data[f]=val
    def __setitem__(self,key,val):
        # handle mask/boolean selection or nested list assignment
        if isinstance(val,_Arr):
            vd=val.data
        elif isinstance(val,(list,tuple)):
            vd=list(val)
        else:
            vd=None
        idxs=list(self._idx(key))
        if vd is None:
            for f,_ in idxs: self.data[f]=val
        else:
            # Broadcast scalar array or flat
            if len(vd)==len(idxs):
                for (f,_),v in zip(idxs,vd): self.data[f]=v
            else:
                for f,_ in idxs: self.data[f]=vd[0]
    def __getitem__(self,key):
        idxs=list(self._idx(key))
        if len(idxs)==1: return self.data[idxs[0][0]]
        return _Arr([len(idxs)], [self.data[f] for f,_ in idxs])
    def transpose(self, axes):
        # only used as f.transpose((1,0,...)) -> returns array with permuted shape
        dims=self.shape; nd=len(dims)
        newshape=[dims[a] for a in axes]
        out=[0.0]*len(self.data)
        strides=[]; s=1
        for d in reversed(dims): strides.append(s); s*=d
        strides=list(reversed(strides))
        for f,_ in self._idx(tuple(slice(0,d) for d in dims)):
            # decode f
            rem=f; coords=[0]*nd
            for a in range(nd):
                coords[a]=(rem//strides[a]); rem%=strides[a]
            newcoords=[coords[axes[a]] for a in range(nd)]
            nf=sum(newcoords[a]*_st(newshape,a) for a in range(nd))
            out[nf]=self.data[f]
        return _Arr(newshape,out)
    def __sub__(self,o): return _Arr(self.shape,[a-b for a,b in zip(self.data,o.data)])
    def __abs__(self): return _Arr(self.shape,[abs(a) for a in self.data])
    def max(self): return max(self.data) if self.data else 0.0
    @property
    def flat(self): return _Iter(self.data)
def _st(shape,a):
    s=1
    for d in shape[a+1:]: s*=d
    return s
class _Iter:
    def __init__(self,d): self.d=d
    def __iter__(self): return iter(self.d)
def _prod(ranges):
    if not ranges: yield (); return
    for x in ranges[0]:
        for rest in _prod(ranges[1:]):
            yield (x,)+rest
