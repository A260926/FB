import numpy as np,tracemalloc
from padasip.filters import FilterRLS
r=np.random.default_rng(630)
x=r.normal(size=(243,4));x[:,0]*=7000;x[:,1]=x[:,0]+.23*x[:,1]
d=x@np.array([.37,-.38,1.,-.4])+r.normal(size=len(x))*.01
m=FilterRLS(4,mu=.958,eps=.1,w='zeros')
m.run(d,x)
w=.958**(np.arange(len(x)-1,-1,-1)/2)
ref=np.linalg.lstsq(np.vstack((x*w[:,None],np.eye(4)*np.sqrt(.1*.958**len(x)))),np.r_[d*w,np.zeros(4)],rcond=None)[0]
print("report coefficient gap",max(abs(ref-m.w)),"asymmetry",abs(m.R-m.R.T).max())
a=r.normal(size=(4257,6));b=r.normal(size=len(a));m=FilterRLS(6,mu=.991,w="zeros")
tracemalloc.start();result=m.run(b,a);print("report extra",tracemalloc.get_traced_memory()[1]-sum(v.nbytes for v in result))
