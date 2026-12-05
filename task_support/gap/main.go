package main
import("encoding/json";"fmt";flags "github.com/hanzoai/flags/go")
func main(){
 var d []flags.Def
 if err:=json.Unmarshal([]byte(`[{"key":"base","active":true},{"key":"child","active":true,"filters":{"groups":[{"properties":[{"type":"flag","key":"base","operator":"flag_evaluates_to","value":true}]}]}}]`),&d);err!=nil{panic(err)}
 r:=flags.Evaluate(d,flags.Context{DistinctID:"buyer"}); _,child:=r.FeatureFlags["child"]
 if !r.IsEnabled("base")||child||!r.ErrorsWhileComputingFlags{panic("unexpected upstream baseline")}
 fmt.Println("GAP base=true child=omitted errors=true: TypeFlag unresolved")
}
