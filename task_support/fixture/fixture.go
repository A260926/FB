package fixture

import (
 "bytes"
 "encoding/binary"
 pe "github.com/Binject/debug/pe"
)

// Image builds inert PE metadata, with no executable instructions or external input.
func Image(wide bool) []byte {
 const hdr=0x400
 out:=make([]byte,0xc00)
 put16:=func(i int,v uint16){binary.LittleEndian.PutUint16(out[i:],v)}
 put32:=func(i int,v uint32){binary.LittleEndian.PutUint32(out[i:],v)}
 put64:=func(i int,v uint64){binary.LittleEndian.PutUint64(out[i:],v)}
 copy(out,"MZ");put32(0x3c,0x80);copy(out[0x80:],"PE\x00\x00")
 machine:=uint16(pe.IMAGE_FILE_MACHINE_I386);optSize:=uint16(224);base:=uint64(0x400000)
 if wide {machine=pe.IMAGE_FILE_MACHINE_AMD64;optSize=240;base=0x140000000}
 fh:=pe.FileHeader{Machine:machine,NumberOfSections:4,SizeOfOptionalHeader:optSize,Characteristics:2}
 b:=new(bytes.Buffer);_ = binary.Write(b,binary.LittleEndian,fh);copy(out[0x84:],b.Bytes())
 dirs:=[16]pe.DataDirectory{}
 dirs[pe.IMAGE_DIRECTORY_ENTRY_IMPORT]=pe.DataDirectory{VirtualAddress:0x1200,Size:40}
 dirs[pe.IMAGE_DIRECTORY_ENTRY_IAT]=pe.DataDirectory{VirtualAddress:0x1260,Size:8}
 dirs[pe.IMAGE_DIRECTORY_ENTRY_BASERELOC]=pe.DataDirectory{VirtualAddress:0x1600,Size:12}
 b.Reset()
 if wide {dirs[pe.IMAGE_DIRECTORY_ENTRY_IAT].Size=16;h:=pe.OptionalHeader64{Magic:0x20b,ImageBase:base,SectionAlignment:512,FileAlignment:512,SizeOfImage:0x1800,SizeOfHeaders:hdr,Subsystem:3,NumberOfRvaAndSizes:16,DataDirectory:dirs};_ = binary.Write(b,binary.LittleEndian,h)} else {h:=pe.OptionalHeader32{Magic:0x10b,ImageBase:uint32(base),SectionAlignment:512,FileAlignment:512,SizeOfImage:0x1800,SizeOfHeaders:hdr,Subsystem:3,NumberOfRvaAndSizes:16,DataDirectory:dirs};_ = binary.Write(b,binary.LittleEndian,h)}
 copy(out[0x98:],b.Bytes());table:=0x98+int(optSize)
 for i,name:=range []string{".data",".idata",".names",".reloc"} {
  j:=table+i*40;copy(out[j:],name);put32(j+8,512);put32(j+12,uint32(0x1000+i*512));put32(j+16,512);put32(j+20,uint32(hdr+i*512));put32(j+36,0x40000040)
 }
 // All import objects remain in .idata for the existing baseline reader.
 put32(0x600,0x1240);put32(0x60c,0x1280);put32(0x610,0x1260)
 copy(out[0x680:],"synthetic.dll\x00");copy(out[0x6a2:],"SyntheticFunction\x00")
 if wide {put64(0x640,0x12a0);put64(0x660,0x12a0);put64(0x410,base+0x1440);put64(0x820,base+0x1080)} else {put32(0x640,0x12a0);put32(0x660,0x12a0);put32(0x410,uint32(base+0x1440));put32(0x820,uint32(base+0x1080))}
 copy(out[0x480:],"DATA_SENTINEL\x00");copy(out[0x840:],"NAME_SENTINEL\x00")
 put32(0xa00,0x1000);put32(0xa04,12);typ:=uint16(3);if wide {typ=10};put16(0xa08,typ<<12|0x10);put16(0xa0a,typ<<12|0x420)
 return out
}
