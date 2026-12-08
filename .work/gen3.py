import os
# same size, varying event shape
n_target=4_500_000
def w(name,s):
    open('.work/'+name,'w').write(s); print(name, os.path.getsize('.work/'+name))
# 1 event per doc: one huge start tag with many attrs
attrs=' '.join("a%d='v'"%j for j in range(12))
s="<stream xmlns='jabber:client' %s>"%(attrs)
while len(s)<n_target: s+="<m a='1' b='2' c='3' d='4'/>"
s+="</stream>"
w('shape_selfclose.xml',s)
# 2 events per element: start+end only
s="<stream xmlns='jabber:client'>"
while len(s)<n_target: s+="<m a='1' b='2' c='3' d='4'></m>"
s+="</stream>"
w('shape_startend.xml',s)
# text heavy elements
s="<stream xmlns='jabber:client'>"
while len(s)<n_target: s+="<m a='1' b='2' c='3' d='4'>some text here</m>"
s+="</stream>"
w('shape_text.xml',s)
