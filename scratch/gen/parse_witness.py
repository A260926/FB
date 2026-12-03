#!/usr/bin/env python3
# Parse witness-a first slice canonically to extract intra MB bit patterns.
import sys

data = open('fixtures/witness-a.m2v','rb').read()
i = data.find(b'\x00\x00\x01\x01')
payload = data[i+4:i+4+13]
bits = ''.join(f'{b:08b}' for b in payload)

class BR:
    def __init__(self, s): self.s=s; self.p=0
    def read(self,n):
        v=int(self.s[self.p:self.p+n],2); self.p+=n; return v
    def peek(self,n): return int(self.s[self.p:self.p+n],2)
    def align(self): pass

# VLC tables (code bitstring -> (symbol, length)) built from vlc.h semantics.
# MBA increment canonical codes (MPEG-2 Table B.2 macroblock_address_increment):
MBA_CODES = {  # code: increment
 '1':1,
 '011':2,'010':3,
 '0011':4,'0010':5,
 '00011':6,'00010':7,
 '0000111':8,'0000110':9,'0000101':10,'0000100':11,
 '000001111':12,'000001110':13,'000001101':14,'000001100':15,
 '0000010111':16,'0000010110':17,'0000010101':18,'0000010100':19,
 '00000100111':20,'00000100110':21,'00000100101':22,'00000100100':23,
 '000001000111':24,'000001000110':25,'000001000101':26,'000001000100':27,
 '0000010000111':28,'0000010000110':29,'0000010000101':30,'0000010000100':31,
 '00000100000111':32,'00000100000110':33,
}
def vlc(br, table):
    for L in range(1,17):
        code=br.s[br.p:br.p+L]
        if code in table:
            br.p+=L; return table[code], code
    raise Exception('no vlc at '+br.s[br.p:br.p+16])

# DC size codes from DC_lum_5 / DC_chrom_5 (derive canonical codewords from table)
# lum: size0='100'(len3); size1 codes '00'(len2) [entries0-7]; size2 '01'(len2)[8-15];
# size3 '101'(len3)[20-23]; size4 '110'(len3)[24-27]; size5 '1110'(len4)[28-29]; size6 '11110'(len5)[30]
DC_LUM = {'100':(0,0),'00':(1,1),'01':(2,2),'101':(3,3),'110':(4,4),'1110':(5,5),'11110':(6,6),
          '111110':(7,7),'1111110':(8,8),'11111110':(9,9),'111111110':(10,10),'111111111':(11,11)}
DC_CHR = {'00':(0,0),'01':(1,1),'10':(2,2),'110':(3,3),'1110':(4,4),'11110':(5,5),
          '111110':(6,6),'1111110':(7,7),'11111110':(8,8),'111111110':(9,9),'111111111':(10,10)}
EOB = '10'

def dc_diff_signed(size, raw):
    # decoder: dc_diff = UBITS(size) - SBITS(~bit_buf,1) where SBITS(~buf,1) = sign bit of (~buf)
    # equivalent standard: if raw < 2^(size-1): diff=raw else diff=raw-(1<<size)
    if size==0: return 0
    return raw - (1<<size) if raw >= (1<<(size-1)) else raw

br=BR(bits)
qs=br.read(5); extra=br.read(1)
print('qs',qs,'extra',extra,'pos',br.p)
for mb in range(4):
    inc,code=vlc(br,MBA_CODES)
    print(f'MB{mb} MBA inc={inc} code={code} pos={br.p}')
    # MB_I: top bit 1 -> intra plain code '1'; top bit 0 -> intra+quant code '01'
    mcode=br.s[br.p]
    if mcode=='1':
        br.read(1); print('  mode INTRA code=1')
    else:
        c=br.read(2); print('  mode code',c)
        qsc=br.read(5); print('  mb quant',qsc)
    dct=br.read(1); print('  dct_type bit',dct)
    # 4 luma blocks then cb cr
    for blk in range(6):
        is_chr = blk>=4
        dctab = DC_CHR if is_chr else DC_LUM
        (size,sz),dcoded = vlc(br,dctab)
        diffbits=''
        if size:
            raw=br.read(size); diff=dc_diff_signed(size,raw); diffbits=bits[br.p-size:br.p]
        else:
            diff=0
        eob=br.read(2)
        print(f'  block{blk} {"Cb" if blk==4 else "Cr" if blk==5 else "Y"+str(blk)} DCcode={dcoded} size={size} diff={diff} diffbits={diffbits} EOB={eob} pos={br.p}')
print('remaining bits:',bits[br.p:])
