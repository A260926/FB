package main
import (
 "fmt"
 "os"
 "strings"
 "github.com/google/go-flow-levee/task_support/fixture"
 "github.com/google/go-flow-levee/internal/pkg/config"
 "github.com/google/go-flow-levee/internal/pkg/levee"
 "github.com/google/go-flow-levee/internal/pkg/fieldtags"
 "github.com/google/go-flow-levee/internal/pkg/fieldpropagator"
 "github.com/google/go-flow-levee/internal/pkg/source"
 "github.com/google/go-flow-levee/internal/pkg/suppression"
 "golang.org/x/tools/go/analysis"
 "golang.org/x/tools/go/analysis/passes/buildssa"
 "golang.org/x/tools/go/ssa"
)
func main(){
 enabled:=len(os.Args)==2&&os.Args[1]=="target"
 extra:="";if enabled{extra=`,"DeferFlow":true`}
 config.SetBytes([]byte(fmt.Sprintf(`{"Sources":[{"Package":"fixture","Type":"Secret"}],"Sinks":[{"Package":"fixture","Method":"Sink"}]%s}`,extra)))
 u,err:=fixture.Build(fixture.Program);if err!=nil{panic(err)}
 var functions []*ssa.Function
 for _,m:=range u.Pkg.Members{if f,ok:=m.(*ssa.Function);ok{functions=append(functions,f)}}
 pass:=&analysis.Pass{Fset:u.Fset,Files:u.Files,Pkg:u.Types,TypesInfo:u.Info,ResultOf:map[*analysis.Analyzer]interface{}{
  buildssa.Analyzer:&buildssa.SSA{Pkg:u.Pkg,SrcFuncs:functions},fieldtags.Analyzer:fieldtags.ResultType{},fieldpropagator.Analyzer:fieldpropagator.ResultType{},
 }}
 direct,deferred:=0,0
 pass.Report=func(d analysis.Diagnostic){if strings.Contains(d.Message,"deferred source reached sink"){deferred++}else if strings.Contains(d.Message,"a source has reached a sink"){direct++}}
 pass.Analyzer=suppression.Analyzer;sup,err:=suppression.Analyzer.Run(pass);if err!=nil{panic(err)};pass.ResultOf[suppression.Analyzer]=sup
 pass.Analyzer=source.Analyzer;src,err:=source.Analyzer.Run(pass);if err!=nil{panic(err)};pass.ResultOf[source.Analyzer]=src
 pass.Analyzer=levee.Analyzer;_,err=levee.Analyzer.Run(pass);if err!=nil{panic(err)}
 expected:=0;if enabled{expected=4}
 if direct!=1||deferred!=expected{fmt.Fprintf(os.Stderr,"direct=%d deferred=%d expected_deferred=%d\n",direct,deferred,expected);os.Exit(4)}
 fmt.Printf("ANALYZER_COMPLETE direct=%d deferred=%d enabled=%t\n",direct,deferred,enabled)
}
