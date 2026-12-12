"""Exchange synthetic palette animations and inspect their emitted GIF."""
from dataclasses import dataclass
from pathlib import Path
import random
import struct
import subprocess
import sys


@dataclass
class Clip:
    w: int
    h: int
    depth: int
    background: int
    loop: int
    frames: list


def palette(depth):
    return b''.join(bytes((c,(19+37*c)%256,(163+71*c)%256))
                    for c in range(1<<depth))


def generate(w,h,depth,bg,loop,variant,style):
    rng = random.Random(variant)
    n = w*h
    frames = []
    if style == 'stripes':
        frozen = bytes((i//w+3*(i%w)//4+variant) % (1<<depth) for i in range(n))
        for frame,delay in enumerate((11,0,36,17,17)):
            pixels = bytearray(frozen)
            if frame in (2,3,4):
                for y in range(1,min(h,4)):
                    for x in range(frame,min(w,frame+3)):
                        pixels[y*w+x] = (1<<depth)-1
            frames.append((delay,bytes(pixels)))
    elif style == 'alpha':
        for frame,delay in enumerate((0,9,24,24,15,2)):
            pixels=bytearray([bg])*n
            if frame != 3:
                for y in range(frame % 3, 1+min(h-1,frame%3+2)):
                    for x in range(frame,min(w,frame+5)):
                        pixels[y*w+x]=(variant+frame+x+y)%(1<<depth)
            frames.append((delay,bytes(pixels)))
    elif style == 'short':
        frames=[(0,bytes(rng.randrange(1<<depth) for i in range(n)))]
    elif style == 'dither':
        for frame,delay in enumerate((13,26,13,27)):
            pixels=bytes(rng.randrange(1<<depth) for i in range(n))
            frames.append((delay,pixels))
    else:
        raise ValueError(style)
    return Clip(w,h,depth,bg,loop,frames)


def exchange(exe, path, clip):
    source=palette(clip.depth)+b''.join(struct.pack('<H',delay)+pixels for delay,pixels in clip.frames)
    proc=subprocess.run([str(exe),str(path),str(clip.w),str(clip.h),str(clip.depth),
                         str(clip.background),str(clip.loop)], input=source,
                        stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True)
    return path.read_bytes(),int(proc.stdout)


def expand(data, size, limit):
    clear=1<<size
    dictionary=[]
    width=size+1
    last=None
    offset=0
    result=bytearray()
    saw_clear=False
    max_width=width
    resets=0
    while offset+width<=8*len(data):
        window=int.from_bytes(data[offset//8:offset//8+3],'little') >> (offset%8)
        code=window & ((1<<width)-1)
        offset+=width
        if code==clear:
            dictionary=[bytes((i,)) for i in range(clear)]+[None,None]
            width=size+1
            last=None
            saw_clear=True
            resets+=1
        elif not saw_clear:
            raise ValueError('missing initial clear')
        elif code==clear+1:
            if len(result)!=limit:
                raise ValueError('pixel count differs')
            return bytes(result), max_width, resets
        else:
            if code<len(dictionary):
                word=dictionary[code]
            elif code==len(dictionary) and last and len(dictionary)<4096:
                word=last+last[:1]
            else:
                raise ValueError('unknown LZW index')
            result.extend(word)
            if len(result)>limit:
                raise ValueError('too many pixels')
            if last and len(dictionary)<4096:
                dictionary.append(last+word[:1])
                if len(dictionary)==(1<<width) and width<12:
                    width+=1
                    max_width=max(max_width,width)
            last=word
    raise ValueError(f'missing end code at width {width}; decoded {len(result)} pixels')


def parse(raw):
    if raw[:6]!=b'GIF89a':
        raise ValueError('header')
    w,h,flags,bg,_=struct.unpack_from('<HHBBB',raw,6)
    table_size=1<<((flags&7)+1)
    data=raw[13:13+3*table_size]
    table=tuple(data[i:i+3] for i in range(0,len(data),3))
    offset=13+3*table_size
    loop=-1
    control=(0,None,0)
    frames=[]

    def blocks():
        nonlocal offset
        out=[]
        while raw[offset]:
            size=raw[offset]
            offset+=1
            out.append(raw[offset:offset+size])
            offset+=size
        offset+=1
        return out

    while offset<len(raw):
        tag=raw[offset]
        offset+=1
        if tag==0x3b:
            if offset!=len(raw):
                raise ValueError('bytes after trailer')
            return w,h,bg,table,loop,frames
        if tag==0x21:
            label=raw[offset]
            offset+=1
            if label==0xf9:
                if raw[offset] != 4 or raw[offset+5] != 0:
                    raise ValueError('control block length')
                state,delay,trans=struct.unpack_from('<BHB',raw,offset+1)
                control=(delay,trans if state&1 else None,(state>>2)&7)
                offset+=6
            else:
                records=blocks()
                if label==0xff and records and records[0]==b'NETSCAPE2.0':
                    loop=struct.unpack_from('<H',records[1],1)[0]
            continue
        if tag!=0x2c:
            raise ValueError('unexpected frame tag')
        x,y,width,height,picture=struct.unpack_from('<HHHHB',raw,offset)
        if picture!=0 or not width or not height or x+width>w or y+height>h:
            raise ValueError('unexpected image geometry')
        offset+=9
        size=raw[offset]
        offset+=1
        decoded, code_width, resets=expand(b''.join(blocks()),size,width*height)
        frames.append((x,y,width,height,*control,decoded,code_width,resets))
        control=(0,None,0)
    raise ValueError('missing trailer')


def visible_errors(decoded, clip):
    w,h,bg,table,loop,frames=decoded
    if (w,h,loop)!=(clip.w,clip.h,clip.loop) or len(frames)!=len(clip.frames):
        raise ValueError('wrong display header or frame count')
    expected_table=palette(clip.depth)
    if b''.join(table)!=expected_table:
        raise ValueError('palette changed')
    if not 0<=bg<len(table):
        raise ValueError('global background must be a real palette entry')
    errors=0
    clear=None if clip.background>=0 else table[bg]
    canvas=[clear]*(w*h)
    old_box=None
    old_disposal=0
    prior=None
    for i,(frame,(want_delay,want)) in enumerate(zip(frames,clip.frames)):
        x,y,fw,fh,delay,trans,disposal,pixels,_,_=frame
        if delay!=want_delay:
            raise ValueError('delay changed')
        if clip.background>=0:
            if trans!=clip.background or disposal!=2 or bg!=clip.background:
                raise ValueError('transparent clearing semantics changed')
        elif trans is not None or disposal not in (0,1):
            errors+=1
        if i==0:
            want_box=(0,0,w,h)
        else:
            reference=prior if clip.background<0 else bytes([clip.background])*(w*h)
            changed=[j for j,pixel in enumerate(want) if pixel!=reference[j]]
            if changed:
                xx=[j%w for j in changed]; yy=[j//w for j in changed]
                want_box=min(xx),min(yy),max(xx)-min(xx)+1,max(yy)-min(yy)+1
            else:
                want_box=(0,0,1,1)
        if (x,y,fw,fh)!=want_box:
            raise ValueError('frame crop changed')
        if old_disposal==2:
            ox,oy,ow,oh=old_box
            for j in range(oy,oy+oh):
                canvas[j*w+ox:j*w+ox+ow]=[clear]*ow
        for j in range(fh):
            for k in range(fw):
                index=pixels[j*fw+k]
                if index!=trans:
                    canvas[(y+j)*w+x+k]=table[index]
        wanted=[None if c==clip.background else table[c] for c in want]
        errors+=sum(a!=b for a,b in zip(canvas,wanted))
        old_box=x,y,fw,fh
        old_disposal=disposal
        prior=want
    return errors


def find_short_failure(exe,work):
    for n in range(10,30):
        for variant in range(8):
            clip=generate(n,1,2,0,-1,variant,'short')
            try:
                parse(exchange(exe,work/'probe.gif',clip)[0])
            except ValueError as exc:
                if 'missing end code' in str(exc):
                    print(f'Short image {n} pixels, case {variant}: {exc}')
                    return n,variant
    return None


def main():
    exe=Path(sys.argv[1])
    work=Path(sys.argv[2])
    scene=generate(16,6,8,-1,3,12,'stripes')
    raw,_=exchange(exe,work/'checkpoint.gif',scene)
    decoded=parse(raw)
    transparent=[frame[5] for frame in decoded[-1] if frame[4]]
    print('Opaque animation control indices:',transparent)
    path=work/'postcard.gif'
    raw,heap=exchange(exe,path,generate(96,64,8,0,0,834,'dither'))
    print(f'Heap bytes requested per frame: {heap}')
    find_short_failure(exe,work)


if __name__=='__main__':
    main()
