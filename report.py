import time
from scikit_posthocs import posthoc_nemenyi,posthoc_dscf
import numpy as np
def compare(offset):
 values=[[offset+x for x in group]+[None] for group in [[1,4,3,1,2],[4,4,7,8],[1,1,1],[],[1,1,1]]]
 for test in [posthoc_dscf,posthoc_nemenyi]:
  try:
   m=test(values);print(test.__name__,list(m.index),m.loc[1,2],m.loc[3,5])
  except Exception as err:print(type(err).__name__,err)
compare(0)
compare(2**58)
raw=[[(k*11+j)%58 for k in range(8500)] for j in range(6)]
t=time.process_time()
for test in [posthoc_dscf,posthoc_nemenyi]:test(raw)
print('report CPU',time.process_time()-t)
