// Package fixture constructs a small, normal fragmented MP4 without a codec dependency.
package fixture
import("bytes";"encoding/binary")
func U32(n uint32)[]byte{b:=make([]byte,4);binary.BigEndian.PutUint32(b,n);return b}
func Box(kind string, parts ...[]byte)[]byte{p:=bytes.Join(parts,nil);return append(append(U32(uint32(len(p)+8)),[]byte(kind)...),p...)}
func Full(kind string, flags uint32, parts ...[]byte)[]byte{return Box(kind,append([][]byte{U32(flags)},parts...)...)}
// Simple has one track and two marked samples; offsets and expected bytes are explicit.
func Simple()[]byte{
 tfhd:=Full("tfhd",0x020018,U32(7),U32(10),U32(4))
 tfdt:=Full("tfdt",0,U32(100))
 trun:=Full("trun",1,U32(2),U32(0))
 moof:=Box("moof",Full("mfhd",0,U32(1)),Box("traf",tfhd,tfdt,trun))
 off:=uint32(len(moof)+8)
 trun=Full("trun",1,U32(2),U32(off))
 moof=Box("moof",Full("mfhd",0,U32(1)),Box("traf",tfhd,tfdt,trun))
 return append(moof,Box("mdat",[]byte("A001B002"))...)
}
