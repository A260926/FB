package main
import("fmt";lua "github.com/yuin/gopher-lua")
func must(ok bool,s string){if !ok{panic(s)}}
func main(){L:=lua.NewState();defer L.Close();before,yk,pk:=0,0,0
L.SetGlobal("pause",L.NewFunction(func(s *lua.LState)int{before++;return s.YieldK("yieldctx",func(s *lua.LState,st lua.ContinuationStatus,ctx any)int{yk++;must(st==lua.ContinuationYield&&ctx=="yieldctx","yield continuation context");s.Push(s.Get(1));return 1},lua.LString("pause"))}))
L.SetGlobal("outer",L.NewFunction(func(s *lua.LState)int{s.Push(s.GetGlobal("inner"));return s.PCallK(0,1,nil,"protectctx",func(s *lua.LState,st lua.ContinuationStatus,ctx any)int{pk++;must(st==lua.ContinuationOK&&ctx=="protectctx","pcall continuation context");s.Push(s.Get(-1).(lua.LNumber)+10);return 1})}))
e:=L.DoString(`function inner() local n=pause();return n+1 end;function work() return outer() end`);if e!=nil{panic(e)};th,c:=L.NewThread();if c!=nil{defer c()};fn:=L.GetGlobal("work").(*lua.LFunction);st,e,v:=L.Resume(th,fn);must(e==nil&&st==lua.ResumeYield&&len(v)==1&&v[0]==lua.LString("pause"),"first yield");must(before==1&&yk==0&&pk==0,"callbacks ran early");st,e,v=L.Resume(th,fn,lua.LNumber(4));must(e==nil&&st==lua.ResumeOK&&len(v)==1&&v[0]==lua.LNumber(15),"protected continuation result");must(before==1&&yk==1&&pk==1,"callback count");fmt.Println("LUA_CONTINUATION_CONSUMER_OK")}
