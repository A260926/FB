package main
import (
 "bytes"
 "fmt"
 "strings"
 jet "github.com/CloudyKit/jet/v6"
)
type Data struct { Value, URL, Query string; Count int }
func main() {
 l:=jet.NewInMemLoader()
 l.Set("base", `<h1>{{block value()}}{{.Value}}{{end}}</h1>|<a title="{{yield value()}}" href="{{.URL}}">x</a>|{{include "part"}}`)
 l.Set("child", `{{extends "base"}}{{block value()}}{{.Value}}{{end}}`)
 l.Set("part", `{{.Count}}`)
 l.Set("query", `<a href="/search?q={{.Query}}">search</a>`)
 s:=jet.NewSet(l); count:=0
 check:=func(ok bool) {if !ok {panic("baseline assertion failed")};count++}
 render:=func(name string,data Data) string {
  t,e:=s.GetTemplate(name);if e!=nil {panic(e)}
  var b bytes.Buffer;if e=t.Execute(&b,nil,data);e!=nil {panic(e)};return b.String()
 }
 out:=render("child",Data{Value:"<A&B>",URL:"javascript:alert(7)",Count:7})
 check(out==`<h1>&lt;A&amp;B&gt;</h1>|<a title="&lt;A&amp;B&gt;" href="javascript:alert(7)">x</a>|7`)
 check(strings.Count(out,"&lt;A&amp;B&gt;")==2)
 check(strings.HasSuffix(out,"|7"))
 q:=render("query",Data{Query:"a&b=c+d"})
 check(q==`<a href="/search?q=a&amp;b=c+d">search</a>`)
 check(!strings.Contains(q,"%26"))
 fmt.Println("inherited_render="+out)
 fmt.Println("query_render="+q)
 fmt.Printf("BASELINE_OK checks=%d include_count=7\n",count)
}
