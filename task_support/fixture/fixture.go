package fixture
import "encoding/binary"
// Image is a benign sectionless ELF with one file-backed load segment and an empty dynamic table.
func Image() []byte {
 b:=make([]byte,1024);copy(b,[]byte{0x7f,'E','L','F',2,1,1})
 u16:=func(o int,v uint16){binary.LittleEndian.PutUint16(b[o:],v)}
 u32:=func(o int,v uint32){binary.LittleEndian.PutUint32(b[o:],v)}
 u64:=func(o int,v uint64){binary.LittleEndian.PutUint64(b[o:],v)}
 u16(16,3);u16(18,62);u32(20,1);u64(32,64);u16(52,64);u16(54,56);u16(56,2)
 u32(64,1);u32(68,6);u64(72,0);u64(80,0x400000);u64(96,1024);u64(104,2048);u64(112,0x1000)
 u32(120,2);u32(124,6);u64(128,512);u64(136,0x400200);u64(152,16);u64(160,16);u64(168,8)
 return b
}
