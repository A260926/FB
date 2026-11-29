package main

import (
    "bytes"
    "encoding/binary"
    "fmt"
    "github.com/yalue/elf_reader"
    "github.com/yalue/elf_reader/task_support/fixture"
)
func must(ok bool) { if !ok { panic("ELF production baseline assertion failed") } }
func main() {
    for _, entry := range []struct{name string;order binary.ByteOrder}{{"little",binary.LittleEndian},{"big",binary.BigEndian}} {
        raw:=fixture.Image(entry.order)
        original:=append([]byte(nil),raw...)
        f,err:=elf_reader.ParseELF64File(raw);must(err==nil)
        must(f.Header.Class==2 && f.Header.Machine==62 && f.GetSectionCount()==5 && f.GetSegmentCount()==1)
        text,e:=f.GetSectionContent(2);must(e==nil && len(text)==16 && text[0]==0x90)
        name,e:=f.GetSectionName(3);must(e==nil && name==".eh_frame")
        frame,e:=f.GetSectionContent(3);must(e==nil && len(frame)==52 && entry.order.Uint32(frame[:4])==20)
        must(entry.order.Uint32(frame[28:32])==28)
        name,e=f.GetSectionName(4);must(e==nil && name==".gcc_except_table")
        lsda,e:=f.GetSectionContent(4);must(e==nil && bytes.Equal(lsda,[]byte{0xff,0xff,1,4,0,16,8,0}))
        seg,e:=f.GetSegmentContent(0);must(e==nil && len(seg)==len(raw))
        must(bytes.Equal(raw,original))
        fmt.Printf("ELF_BASELINE endian=%s sections=%d programs=%d text_size=%d eh_size=%d lsda_size=%d\n",entry.name,f.GetSectionCount(),f.GetSegmentCount(),len(text),len(frame),len(lsda))
    }
}
