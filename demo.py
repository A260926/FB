import pandas as pd,numpy as np,time
from benford.benford import Base
from benford.utils import get_digs
for values,dp in [(np.array([10**16-1,10**16,1201]),2),(np.array([.29,1.15,-.07]),2),(np.array([3.5e-7,1.8e-9]),"infer")]:
 for fun in (Base,get_digs):
  try:print("report",fun.__name__,fun(values,dp)[["ZN","F1D","SD"]].values.tolist())
  except Exception as e:print("report",fun.__name__,type(e).__name__)
x=np.arange(1,3301)
t=time.process_time(); Base(x,2);get_digs(x);print("report cpu",time.process_time()-t)
