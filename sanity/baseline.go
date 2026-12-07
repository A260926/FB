package main
import("fmt";p "github.com/alecthomas/participle/v2")
type Record struct{Name string `parser:"@Ident"`;Number int `parser:"\"=\" @Int"`}
func main(){parser:=p.MustBuild[Record]();v,e:=parser.ParseString("baseline.dsl","sample=42");if e!=nil||v.Name!="sample"||v.Number!=42{panic(fmt.Sprintf("%+v %v",v,e))};fmt.Println("PARTICIPLE_BASELINE_RECORD_42_OK")}
