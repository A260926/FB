import sys
data=open(sys.argv[1],'rb').read()
i=0; don=0
while i+8<=len(data):
    if data[i]==0 and data[i+1]==0 and data[i+2]==1:
        code=data[i+3]
        if code==0xb8:
            ui=int.from_bytes(data[i+4:i+8],'big')
            drop=(ui>>31)&1; h=(ui>>26)&31; m=(ui>>20)&63; s=(ui>>13)&63; f=(ui>>7)&63
            print(f"GOP tc={h:02d}:{m:02d}:{s:02d}{';' if drop else ':'}{f:02d}")
        elif code==0x00 and i+5<len(data):
            tr=((data[i+4]<<2)|((data[i+5]>>6)&3)); pt=(data[i+5]>>3)&7
            if tr==0 or pt==1:
                kind={1:'I',2:'P',3:'B'}.get(pt,'?')
                print(f"  picture decode#{don} tr={tr} {kind}")
            don+=1
        i+=3
    else:
        i+=1
