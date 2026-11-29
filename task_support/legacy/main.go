package main
import (
 "fmt"
 "os"
 "github.com/google/go-flow-levee/task_support/fixture"
 "github.com/google/go-flow-levee/internal/pkg/config"
 "github.com/google/go-flow-levee/internal/pkg/propagation"
 "golang.org/x/tools/go/ssa"
)
func count(fn *ssa.Function)(int,int){
 prop:=propagation.Taint(fn.Params[0],&config.Config{},nil)
 tainted,defers:=0,0
 for _,b:=range fn.Blocks {for _,i:=range b.Instrs {if _,ok:=i.(*ssa.Defer);ok{defers++};if c,ok:=i.(*ssa.Call);ok&&c.Call.StaticCallee()!=nil&&c.Call.StaticCallee().Name()=="Sink"&&prop.IsTainted(c){tainted++}}}
 return tainted,defers
}
func main(){u,e:=fixture.Build(fixture.Program);if e!=nil{panic(e)}
 d,_:=count(u.Pkg.Func("Direct"));s,n:=count(u.Pkg.Func("Snapshot"))
 if d!=1||s!=0||n!=1{fmt.Fprintf(os.Stderr,"direct=%d deferred=%d registrations=%d\n",d,s,n);os.Exit(2)}
 fmt.Printf("BASELINE_COMPLETE direct=%d deferred=%d registrations=%d\n",d,s,n)
}
