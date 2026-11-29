package main
import("bytes";"fmt";"os";"debug/elf";"github.com/aclements/go-obj/obj";"github.com/aclements/go-obj/task_support/fixture")
func must(ok bool){if !ok{panic("baseline assertion")}}
func main(){
 fp,e:=os.Open("obj/testdata/hello-gcc10.3.0-AMD64-rel.o");if e!=nil{panic(e)};defer fp.Close()
 f,e:=obj.Open(fp);if e!=nil{panic(e)};defer f.Close()
 must(f.Info().Arch!=nil && len(f.Sections())>0 && f.NumSyms()>0)
 var size uint64;for _,s:=range f.Sections(){if s.Name==".text"{d,e:=s.Data(s.Bounds());if e!=nil{panic(e)};size=uint64(len(d.B));must(size>0)}};must(size>0)
 fmt.Printf("BASELINE normal sections=%d symbols=%d text_bytes=%d\n",len(f.Sections()),f.NumSyms(),size)
 g,e:=obj.Open(bytes.NewReader(fixture.Image()));if e!=nil{panic(e)};defer g.Close()
 raw:=g.(obj.AsDebugElf).AsDebugElf();must(len(g.Sections())==0 && len(raw.Progs)==2 && raw.Progs[0].Type==elf.PT_LOAD && raw.Progs[1].Type==elf.PT_DYNAMIC)
 must(g.ResolveAddr(0x400300)==nil && raw.Progs[0].Memsz==2048)
 fmt.Println("BASELINE sectionless progs=2 sections=0 memory_bytes=2048 resolve=nil")
}
