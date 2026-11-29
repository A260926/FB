package main
import (
 "bytes"
 "crypto/sha256"
 "fmt"
 macho "github.com/blacktop/go-macho"
 "github.com/blacktop/go-macho/task_support/fixture"
)
func check(b bool){if !b{panic("baseline assertion")}}
func main(){
 for _,scattered:=range []bool{false,true}{
  raw:=fixture.Image(true,scattered)
  f,err:=macho.NewFile(bytes.NewReader(raw));if err!=nil{panic(err)}
  check(len(f.Segments())==1);check(f.Segments()[0].Filesz==0x200)
  cs:=f.CodeSignature();check(cs!=nil && len(cs.CodeDirectories)==1)
  cd:=cs.CodeDirectories[0];slots:=2;if scattered{slots=9};check(len(cd.CodeSlots)==slots && cd.Header.HashSize==32)
  hash:=sha256.Sum256(raw[:16]);check(bytes.Equal(cd.CodeSlots[0].Hash,hash[:]))
  check(cd.CodeSlots[1].Page==16)
  if scattered{check(cd.Scatter.Count==1 && cd.Header.ScatterOffset==56)}
  fmt.Printf("MACHO_BASELINE scatter=%t directories=1 code_slots=%d parsed_second_page=%d executable_bytes=512\n",scattered,len(cd.CodeSlots),cd.CodeSlots[1].Page)
 }
}
