import numpy as np,time
from survive import KaplanMeier,SurvivalData
def run(s):
 k=KaplanMeier().fit(np.array([3,6,9,12]),status=np.array(s))
 try:print("report",k.quantile(np.array([0.,.25-1e-9,.25,.25+1e-9])).values.ravel())
 except Exception as ex: print("report",type(ex).__name__)
run([1,1,0,0]);run([0]*4)
x=np.arange(1,3001)
t=time.process_time();d=SurvivalData(x);d.n_at_risk(x);d.n_events(x);print("report cpu",time.process_time()-t)
