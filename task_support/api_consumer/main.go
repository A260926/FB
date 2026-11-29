package main
import (
 "bytes"
 "encoding/binary"
 "fmt"
 pe "github.com/Binject/debug/pe"
 "github.com/Binject/debug/task_support/fixture"
)
func main(){
 for _,wide:=range []bool{false,true}{
  in:=fixture.Image(wide);saved:=append([]byte(nil),in...)
  p:=pe.LayoutMutation{FileOrder:[]int{2,1,0,3},VirtualOrder:[]int{1,2,0,3},RawPad:[]uint32{0,0,0,0},VirtualPad:[]uint32{0,0,0,0},FaultIndex:-1,MaxOutput:1<<20}
  out,r,e:=pe.MutateLayout(in,p);if e!=nil{panic(e)}
  if !bytes.Equal(in,saved)||bytes.Equal(in,out)||len(r.Sections)!=4||len(r.References)==0||len(r.Relocations)!=2||r.Fault!=nil{panic("mutation contract")}
  original,e:=pe.NewFile(bytes.NewReader(in));if e!=nil{panic(e)}
  variant,vr,e:=original.LayoutVariant(p);if e!=nil||len(vr.Sections)!=4{panic(fmt.Sprint("variant",e))}
  first,e:=variant.Bytes();if e!=nil||!bytes.Equal(first,out){panic("shared writer")}
  for i:=range in {in[i]=0};_ = original.Close()
  second,e:=variant.Bytes();if e!=nil||!bytes.Equal(first,second){panic("variant ownership")}
  f,e:=pe.NewFile(bytes.NewReader(out));if e!=nil||len(f.Sections)!=4{panic(fmt.Sprint("parse",e))}
  // Header size is 0x400; virtual order .idata,.names,.data,.reloc puts .names at0x600.
  // File order .names,.idata,.data,.reloc puts .data at0x800.
  if f.Sections[0].Offset!=0x800||f.Sections[0].VirtualAddress!=0x800||f.Sections[2].VirtualAddress!=0x600 {panic("independent orders")}
  base:=uint64(0x400000);var got uint64
  if wide {base=0x140000000;got=binary.LittleEndian.Uint64(out[0x810:])} else {got=uint64(binary.LittleEndian.Uint32(out[0x810:]))}
  if got!=base+0x640{panic(fmt.Sprint("pointer target",got))}
  fmt.Printf("API_CONSUMER wide=%t remap=ok\n",wide)
 }
}
