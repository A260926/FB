package main
import("fmt";lua "github.com/yuin/gopher-lua")
func main(){L:=lua.NewState();defer L.Close();f,e:=L.LoadString(`local n=coroutine.yield(2);return n+1`);if e!=nil{panic(e)};th,c:=L.NewThread();if c!=nil{defer c()};st,e,v:=L.Resume(th,f);if e!=nil||st!=lua.ResumeYield||len(v)!=1||v[0]!=lua.LNumber(2){panic(fmt.Sprintf("yield %v %v %v",st,e,v))};st,e,v=L.Resume(th,f,lua.LNumber(5));if e!=nil||st!=lua.ResumeOK||len(v)!=1||v[0]!=lua.LNumber(6){panic(fmt.Sprintf("resume %v %v %v",st,e,v))};fmt.Println("LUA_BASELINE_YIELD_2_RESUME_6")}
