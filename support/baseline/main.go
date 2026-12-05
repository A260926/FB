package main
import (
 "fmt"
 "io"
 "os"
 "path"
 "strings"
 p "github.com/flosch/pongo2/v7"
)
type loader map[string]string
func (l loader) Abs(base,name string) string {if path.IsAbs(name){return path.Clean(name)};return path.Join(path.Dir(base),name)}
func (l loader) Get(name string)(io.Reader,error){s,ok:=l[name];if !ok{return nil,fmt.Errorf("missing %s",name)};return strings.NewReader(s),nil}
func main(){
 l:=loader{
 "base.tpl":`<main>{% block body %}base{% endblock %}</main>`,
 "mid.tpl":`{% extends "base.tpl" %}{% block body %}M({{ block.Super }}){% endblock %}`,
 "page.tpl":`{% extends "mid.tpl" %}{% block body %}P({{ block.Super }}) {{ term }} {{n}}{% endblock %}`,
 "cardbase.tpl":`<aside>{% block body %}card{% endblock %}</aside>`,
 "card.tpl":`{% extends "cardbase.tpl" %}{% block body %}C({{ block.Super }}){% endblock %}`,
 "inc.tpl":`{% include "card.tpl" %}`,
 }
 s:=p.NewSet("baseline",l);checks:=0
 check:=func(ok bool){if !ok{panic("baseline assertion failed")};checks++}
 t,e:=s.FromCache("page.tpl");if e!=nil{panic(e)}
 out,e:=t.Execute(p.Context{"term":"<x>","n":9});if e!=nil{panic(e)}
 check(out==`<main>P(M(base)) &lt;x&gt; 9</main>`)
 check(strings.Contains(out," 9</main>"))
 check(strings.Count(out,"base")==1)
 t2,e:=s.FromCache("page.tpl");if e!=nil{panic(e)};check(t==t2)
 inc,e:=s.FromFile("inc.tpl");if e!=nil{panic(e)};card,e:=inc.Execute(nil);if e!=nil{panic(e)}
 check(card==`<aside>C(card)</aside>`)
 if len(os.Args)<2 || os.Args[1]!="target" {
 _,unsupported:=s.FromString(`{% extends layout %}{% block body %}x{% endblock %}`)
 check(unsupported!=nil)
 check(strings.Contains(unsupported.Error(),"requires a template filename as string"))
 fmt.Println("dynamic_extends_rejected="+unsupported.Error())
 }
 fmt.Println("static_chain="+out)
 fmt.Println("independent_include="+card)
 fmt.Printf("BASELINE_OK checks=%d rendered_number=9\n",checks)
}
