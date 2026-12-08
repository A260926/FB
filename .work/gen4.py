import os
n=4_500_000
def w(name,s): open('.work/'+name,'w').write(s); print(name, os.path.getsize('.work/'+name), s.count('<'))
# minimal self-closing with no attrs
s="<stream xmlns='jabber:client'>" + "<m/>"*((n)//4) + "</stream>"
w('shape_min.xml',s)
# open/close pair no attrs
s="<stream xmlns='jabber:client'>" + "<m></m>"*((n)//7) + "</stream>"
w('shape_pair.xml',s)
