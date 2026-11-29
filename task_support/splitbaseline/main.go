package main
import (
 "encoding/binary"
 "fmt"
 er "github.com/yalue/elf_reader"
 "github.com/yalue/elf_reader/task_support/fixture"
)
func must(ok bool) { if !ok { panic("split-base fixture assertion") } }
func main() {
 for _, order := range []binary.ByteOrder{binary.LittleEndian,binary.BigEndian} {
  raw:=fixture.SplitBases(order); f,e:=er.ParseELF64File(raw); must(e==nil)
  text,e:=f.GetSectionContent(2);must(e==nil && len(text)==256)
  frame,e:=f.GetSectionContent(3);must(e==nil && len(frame)==52)
  // Check stored raw offsets directly. No exception parser here.
  must(int64(0x2020)+int64(int32(order.Uint32(frame[32:36])))==0x1000)
  must(order.Uint32(frame[36:40])==0x100)
  lsda,e:=f.GetSectionContent(4);must(e==nil && len(lsda)==16)
  must(lsda[0]==0 && order.Uint64(lsda[1:9])==0x1080)
  must(lsda[9]==0xff && lsda[10]==1 && lsda[11]==4 && lsda[12]==0x10 && lsda[13]==0x10 && lsda[14]==0x20 && lsda[15]==0)
  must(uint64(0x1000)+uint64(lsda[12])==0x1010)
  must(uint64(0x1080)+uint64(lsda[14])==0x10a0)
 }
 fmt.Println("SPLIT_FIXTURE_COMPLETE function=1000 lpstart=1080 protected=1010:1020 landing=10a0 endian=both")
}
