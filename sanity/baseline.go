package main
import("fmt";"reflect";"github.com/expr-lang/expr")
func main(){p,e:=expr.Compile(`let x = 2; map([1,2,3], # * x)`);if e!=nil{panic(e)};v,e:=expr.Run(p,nil);if e!=nil{panic(e)};if !reflect.DeepEqual(v,[]any{2,4,6}){panic(fmt.Sprintf("bad %v",v))};fmt.Println("BASELINE_EXPR_MAP=[2 4 6]")}
