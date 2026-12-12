import numpy as np,tracemalloc
from permetrics import ClassificationMetric
x=np.array([1,2,3,2,3,3,1,3]);y=np.array([1,1,2,2,3,1,2,1])
m=ClassificationMetric(x,y)
print("report F1",m.f1_score(average='micro'),m.f1_score(average='micro',labels=[1,2]))
print("report pred",m.confusion_matrix(normalize='pred')[0][:2,:2],m.confusion_matrix(normalize='pred',labels=[1,2])[0])
m=ClassificationMetric(np.tile(x,4000),np.tile(y,4000))
tracemalloc.start();m.f1_score(average='micro',labels=[1,2]);print("report peak",tracemalloc.get_traced_memory()[1])
