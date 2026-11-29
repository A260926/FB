package fixture

import (
 "crypto/sha256"
 "encoding/binary"
)

// Image creates a little-endian, data-only thin Mach-O, never executed.
func Image(signed, scatter bool) []byte {
 ncmd,cmdsize:=uint32(1),uint32(72)
 if signed {ncmd=2;cmdsize=88}
 b:=make([]byte,0x200)
 le:=binary.LittleEndian
 le.PutUint32(b,0xfeedfacf);le.PutUint32(b[4:],0x1000007);le.PutUint32(b[8:],3)
 le.PutUint32(b[12:],2);le.PutUint32(b[16:],ncmd);le.PutUint32(b[20:],cmdsize)
 le.PutUint32(b[32:],0x19);le.PutUint32(b[36:],72);copy(b[40:],"__TEXT")
 le.PutUint64(b[56:],0x100000000);le.PutUint64(b[64:],0x1000)
 le.PutUint64(b[72:],0);le.PutUint64(b[80:],0x200)
 le.PutUint32(b[88:],7);le.PutUint32(b[92:],5)
 if !signed{return b}
 hashOffset:=uint32(56)
 if scatter{hashOffset=128}
 slots:=uint32(2);if scatter{slots=9}
 cd:=make([]byte,hashOffset+slots*32)
 be:=binary.BigEndian
 be.PutUint32(cd,0xfade0c02);be.PutUint32(cd[4:],uint32(len(cd)))
 be.PutUint32(cd[8:],0x20100);be.PutUint32(cd[12:],2)
 be.PutUint32(cd[16:],hashOffset);be.PutUint32(cd[20:],48)
 be.PutUint32(cd[28:],slots);be.PutUint32(cd[32:],32)
 cd[36]=32;cd[37]=2;cd[39]=4;copy(cd[48:],"fixture\x00")
 if scatter {
  be.PutUint32(cd[32:],0x90);be.PutUint32(cd[44:],56)
  be.PutUint32(cd[56:],1);be.PutUint32(cd[60:],0);be.PutUint64(cd[64:],0)
  be.PutUint32(cd[80:],1);be.PutUint32(cd[84:],8);be.PutUint64(cd[88:],0)
 }
 siglen:=uint32(20+len(cd))
 le.PutUint32(b[104:],0x1d);le.PutUint32(b[108:],16)
 le.PutUint32(b[112:],0x200);le.PutUint32(b[116:],siglen)
 second:=16;if scatter{second=0x80}
 h0:=sha256.Sum256(b[:16]);h1:=sha256.Sum256(b[second:second+16])
 copy(cd[hashOffset:],h0[:]);copy(cd[hashOffset+32:],h1[:])
 sig:=make([]byte,20);be.PutUint32(sig,0xfade0cc0);be.PutUint32(sig[4:],siglen)
 be.PutUint32(sig[8:],1);be.PutUint32(sig[16:],20)
 b=append(b,sig...);return append(b,cd...)
}
