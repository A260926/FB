package main
import (
 "bytes"
 "fmt"
 pe "github.com/Binject/debug/pe"
 "github.com/Binject/debug/task_support/fixture"
)
func main(){
 for _,wide:=range []bool{false,true}{
  in:=fixture.Image(wide);f,e:=pe.NewFile(bytes.NewReader(in));if e!=nil{panic(e)}
  syms,e:=f.ImportedSymbols();if e!=nil||len(syms)!=1||syms[0]!="SyntheticFunction:synthetic.dll"{panic(fmt.Sprint("imports",syms,e))}
  if len(f.Sections)!=4||f.BaseRelocationTable==nil||len(*f.BaseRelocationTable)!=1||len((*f.BaseRelocationTable)[0].BlockItems)!=2{panic("relocation fixture")}
  out,e:=f.Bytes();if e!=nil{panic(e)};again,e:=pe.NewFile(bytes.NewReader(out));if e!=nil{panic(e)}
  got,e:=again.ImportedSymbols();if e!=nil||len(got)!=1||got[0]!=syms[0]||len(out)!=3072{panic(fmt.Sprint("roundtrip",got,e,len(out)))}
  bits:=32;if wide{bits=64};fmt.Printf("BASELINE PE%d sections=4 imports=1 relocations=2 bytes=%d\n",bits,len(out))
 }
}
