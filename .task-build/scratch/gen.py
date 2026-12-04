import struct, sys, os

W=H=64
FS = W*H*3//2  # 6144

def frame8(n):
    y=bytearray()
    for yy in range(H):
        for x in range(W):
            y.append((x*3 + yy*2 + n*17 + (40 if (x>n*3 and x<n*3+12) else 0)) & 255)
    u=bytes((96+n*2)&255 for i in range(32*32))
    v=bytes((136+n*2)&255 for i in range(32*32))
    return bytes(y)+u+v

def write_raw8(path, nframes):
    with open(path,'wb') as f:
        for n in range(nframes):
            f.write(frame8(n))

def write_raw10(path, nframes, shift=2):
    # 10-bit LE samples: 8-bit pattern value shifted left shift
    with open(path,'wb') as f:
        for n in range(nframes):
            fr=frame8(n)
            out=bytearray()
            for b in fr:
                v=(b<<shift) & 0x3FF
                out += struct.pack('<H', v)
            f.write(bytes(out))

def write_y4m10(path, nframes, shift=2, tags=False):
    with open(path,'wb') as f:
        hdr=f"YUV4MPEG2 W{W} H{H} F30:1 Ip A1:1 C420p10\n"
        f.write(hdr.encode())
        for n in range(nframes):
            if tags:
                f.write(f"FRAME XFRAME={n} LABEL=hello-world-tag-{n}\n".encode())
            else:
                f.write(b"FRAME\n")
            fr=frame8(n)
            for b in fr:
                v=(b<<shift)&0x3FF
                f.write(struct.pack('<H', v))

def write_y4m8(path, nframes, ctoken="C420jpeg", tags=False):
    with open(path,'wb') as f:
        f.write(f"YUV4MPEG2 W{W} H{H} F30:1 Ip A1:1 {ctoken} XTEST=ignore-me\n".encode())
        for n in range(nframes):
            if tags:
                f.write(f"FRAME XFRAME={n} TAG=abcdefghijklmnop\n".encode())
            else:
                f.write(b"FRAME\n")
            f.write(frame8(n))

if __name__=='__main__':
    d=sys.argv[1]
    N=int(sys.argv[2]) if len(sys.argv)>2 else 16
    os.makedirs(d, exist_ok=True)
    write_raw8(os.path.join(d,'raw8_%d.yuv'%N), N)
    write_raw10(os.path.join(d,'raw10_%d.yuv'%N), N)
    write_y4m10(os.path.join(d,'y4m10_%d.y4m'%N), N)
    write_y4m8(os.path.join(d,'y4m8jpeg_%d.y4m'%N), N, "C420jpeg")
    write_y4m8(os.path.join(d,'y4m8c420_%d.y4m'%N), N, "C420")
    write_y4m8(os.path.join(d,'y4m8tags_%d.y4m'%N), N, "C420", tags=True)
    print("generated", N, "frames in", d)
