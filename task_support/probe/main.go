package main
import (
 "bytes"
 macho "github.com/blacktop/go-macho"
 "github.com/blacktop/go-macho/task_support/fixture"
)
func main(){
 f,err:=macho.NewFile(bytes.NewReader(fixture.Image(false,false)));if err!=nil{panic(err)}
 report,err:=f.AuditCodeCoverage();if err!=nil{panic(err)}
 if len(report.Regions)!=1 || report.Regions[0].FileOffset!=0 || report.Regions[0].Size!=512{panic("coverage probe")}
 if len(report.Regions[0].Directories)!=1 || report.Regions[0].Directories[0].State!="unsigned"{panic("unsigned state")}
}
