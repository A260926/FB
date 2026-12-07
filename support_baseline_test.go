package expr_test

import (
 "errors"
 "fmt"
 "strings"
 "testing"

 "github.com/expr-lang/expr"
 "github.com/expr-lang/expr/vm"
)

func TestBaselineBaselineRules(t *testing.T) {
 for _,optimized:=range []bool{false,true} {
  t.Run(fmt.Sprint(optimized),func(t *testing.T){
   markCalls,lookupCalls:=0,0
   options:=[]expr.Option{
    expr.Optimize(optimized),
    expr.Function("mark",func(args ...any)(any,error){markCalls++;return args[0],nil},new(func(int)int)),
    expr.Function("lookup",func(args ...any)(any,error){lookupCalls++;return 2*args[0].(int),nil},new(func(int)int)),
   }
   program,err:=expr.Compile(`let base = mark(10); base + sum(map([1, 2, 3], { lookup(#) }))`,options...)
   if err!=nil {t.Fatal(err)}
   if markCalls!=0 || lookupCalls!=0 {t.Fatal("compiler called runtime host")}
   out,err:=expr.Run(program,nil)
   if err!=nil || out!=22 || markCalls!=1 || lookupCalls!=3 {t.Fatalf("out=%v err=%v marks=%d lookups=%d",out,err,markCalls,lookupCalls)}
   lookupCalls=0
   short,err:=expr.Compile(`false && lookup(0) > 0`,options...)
   if err!=nil {t.Fatal(err)}
   out,err=expr.Run(short,nil)
   if err!=nil || out!=false || lookupCalls!=0 {t.Fatalf("short=%v err=%v lookups=%d",out,err,lookupCalls)}
   t.Logf("PRODUCTION result=22 mark=1 lookup=3 short_circuit=0 optimized=%v",optimized)
  })
 }
 cause:=errors.New("host rejected")
 program,err:=expr.Compile(`fail(1) + 2`,expr.Function("fail",func(...any)(any,error){return nil,cause},new(func(int)int)))
 if err!=nil {t.Fatal(err)}
 _,err=expr.Run(program,nil)
 if !errors.Is(err,cause) {t.Fatalf("lost original cause: %v",err)}
 program,err=expr.Compile(`repeat(s, 32)`,expr.Env(map[string]any{"s":"a"}),expr.Optimize(false))
 if err!=nil {t.Fatal(err)}
 _,err=(&vm.VM{MemoryBudget:5}).Run(program,map[string]any{"s":"a"})
 if err==nil || !strings.Contains(err.Error(),"memory budget exceeded") {t.Fatalf("budget: %v",err)}
 t.Log("PRODUCTION host_error_identity=1 budget_rejected=1")
}
