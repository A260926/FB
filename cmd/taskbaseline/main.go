package main
import("fmt";"github.com/d5/tengo/v2")
func main(){ c,e:=tengo.NewScript([]byte("f := func(x) { return x + 1 }; out := f(41)")).Run();if e!=nil || c.Get("out").Int()!=42 {panic(fmt.Sprint(e))};_,e=tengo.NewScript([]byte("f := func() { defer release() }; f()")).Compile();if e==nil{panic("unexpected defer support")};fmt.Println("TENGO_BASELINE out=42 defer_not_supported=true") }
