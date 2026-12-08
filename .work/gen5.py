import os
def test(nattrs, closed):
    attrs=''.join(" a%d='v'\"%j\"".replace('"','') % j for j in [])
    parts="<m"
    for j in range(nattrs): parts+=" a%d='v'"%j
    parts+= "></m>" if closed else "/>"
    return parts
print(test(0,True), test(3,False))
