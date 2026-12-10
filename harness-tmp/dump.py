import sys, struct
d = open(sys.argv[1],'rb').read()
osz,rsz,nobj,root,offtab = struct.unpack('>6xBBQQQ', d[-32:])
offs=[int.from_bytes(d[offtab+i*osz:offtab+(i+1)*osz],'big') for i in range(nobj)]
print("nobj",nobj,"osz",osz,"rsz",rsz,"table@",offtab,"trailer@",len(d)-32)
print("offsets:", offs)
print("monotonic:", all(offs[i]<offs[i+1] for i in range(len(offs)-1)))
print("dups:", len(offs)-len(set(offs)))
