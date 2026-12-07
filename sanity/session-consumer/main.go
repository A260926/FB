package main
import("fmt";"github.com/expr-lang/expr";"github.com/expr-lang/expr/vm")
func must(ok bool,why string){if !ok{panic(why)}}
func main(){
 count:=0; env:=map[string]any{"Tick":func(n int)int{count++;return n}}
 p,e:=expr.Compile(`Tick(1) + Tick(2)`,expr.Env(env));if e!=nil{panic(e)}
 s,e:=vm.NewSourceSession(p,env);if e!=nil{panic(e)}
 v,e:=s.Next();must(e==nil&&!v.Done,"initial pause");must(count==0,"function ran before first pause")
 v,e=s.Continue(nil);must(e==nil&&v.Done&&v.Result==3,"resume result");must(count==2,"business calls replayed")
 must(s.Snapshot().Done,"completed snapshot")
 must(s.Close()==nil&&s.Close()==nil,"idempotent close")
 p,e=expr.Compile(`1+1`);if e!=nil{panic(e)}
 s,e=vm.NewSourceSession(p,nil);if e!=nil{panic(e)}
 v,e=s.Next();must(e==nil&&!v.Done,"second initial pause")
 must(s.Close()==nil,"close paused");_,e=s.Next();must(e!=nil,"next after close")
 fmt.Println("SOURCE_SESSION_CONSUMER=ok")
}
