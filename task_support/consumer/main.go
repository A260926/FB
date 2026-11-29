package main
import (
 "fmt"
 "os"
 "github.com/google/go-flow-levee/task_support/fixture"
 "github.com/google/go-flow-levee/internal/pkg/deferflow"
 "golang.org/x/tools/go/ssa"
)
func main(){
 u,e:=fixture.Build(fixture.Program);if e!=nil{panic(e)}; total:=0
 for _,c:=range fixture.APICases {
  fn:=u.Pkg.Func(c.Name)
  findings,err:=deferflow.Analyze(fn,[]ssa.Value{fn.Params[0]},func(f *ssa.Function)bool{return f!=nil&&f.Name()=="Sink"})
  if err!=nil||len(findings)!=c.Count{fmt.Fprintf(os.Stderr,"%s want=%d got=%d error=%v\n",c.Name,c.Count,len(findings),err);os.Exit(3)}
  for _,f:=range findings{if f.Source==0||f.Defer==0||f.Sink==0||f.Exit==0{panic("missing source/register/sink/exit position")}}
  total+=len(findings)
  fmt.Printf("DEFER_CASE %s findings=%d\n",c.Name,len(findings))
 }
 fmt.Printf("DEFER_API_COMPLETE functions=%d findings=%d\n",len(fixture.APICases),total)
}
