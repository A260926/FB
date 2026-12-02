import sys
W,H,F=64,64,84
out=open(sys.argv[1],'wb')
for f in range(F):
    y=bytes((32+((i+f*2)//4*11+j//4*7)%192) for j in range(H) for i in range(W))
    cb=bytes((96+(i//3+f)%40) for j in range(H//2) for i in range(W//2))
    cr=bytes((112+(j//3+f)%40) for j in range(H//2) for i in range(W//2))
    out.write(y+cb+cr)
out.close()
