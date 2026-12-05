package main

import (
 "encoding/json"
 "fmt"
 flags "github.com/hanzoai/flags/go"
)
func must(ok bool, msg string) { if !ok { panic(msg) } }
func main() {
 var defs []flags.Def
 err := json.Unmarshal([]byte(`[{"key":"geo","filters":{"groups":[{"properties":[{"key":"plan","type":"person","value":"pro","operator":"exact"},{"key":"seats","type":"person","value":10,"operator":"gte"}]}],"payloads":{"true":{"cta":"Upgrade"}}}},{"key":"variant","filters":{"groups":[{"variant":"b"}],"multivariate":{"variants":[{"key":"a","rollout_percentage":100},{"key":"b","rollout_percentage":0}]},"payloads":{"b":{"price":12}}}},{"key":"cohort","filters":{"groups":[{"properties":[{"key":"cohort","value":1,"type":"cohort"}]}]}}]`), &defs)
 must(err==nil,"definitions")
 got:=flags.Evaluate(defs,flags.Context{DistinctID:"user-1",PersonProperties:map[string]any{"plan":"pro","seats":12}})
 must(got.IsEnabled("geo"),"person match"); var p struct{CTA string}; must(got.Payload("geo",&p)&&p.CTA=="Upgrade","payload")
 must(got.Variant("variant")=="b","override"); var v struct{Price int}; must(got.Payload("variant",&v)&&v.Price==12,"variant payload")
 _,ok:=got.FeatureFlags["cohort"]; must(!ok&&got.ErrorsWhileComputingFlags,"unknown cohort")
 off:=flags.Evaluate(defs,flags.Context{DistinctID:"user-1",PersonProperties:map[string]any{"plan":"free","seats":12}})
 must(!off.IsEnabled("geo"),"negative person")
 fmt.Println("BASELINE flags person=true/free=false variant=b price=12 cohort=unknown checks=7")
}
