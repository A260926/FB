package amber

import (
 "bytes"
 "html/template"
 "os"
 "path/filepath"
 "strings"
 "testing"
)

func TestExistingPage(t *testing.T) {
 input := "mixin row($v)\n  li #{$v}\nhtml\n  body\n    a[title=Title] #{Title}\n    if Show\n      ul\n        each $item in Items\n          +row($item)\n"
 tpl, err := Compile(input, Options{PrettyPrint:false})
 if err != nil { t.Fatal(err) }
 var out bytes.Buffer
 err = tpl.Execute(&out, map[string]interface{}{"Title":"<Admin>&", "Show":true, "Items":[]string{"one","<two>"}})
 if err != nil { t.Fatal(err) }
 want := "<html><body><a title=\"&lt;Admin&gt;&amp;\">&lt;Admin&gt;&amp;</a><ul><li>one</li><li>&lt;two&gt;</li></ul></body></html>"
 if strings.TrimSpace(out.String()) != want { t.Fatalf("got %q want %q",out.String(),want) }
 t.Log("OBSERVED page attributes and mixin loop preserve HTML escaping")
}

func TestExistingInheritance(t *testing.T) {
 dir := t.TempDir()
 sources := map[string]string{
  "layout.amber":"html\n  body\n    block content\n      p base\n",
  "leaf.amber":"extends layout\nblock content\n  import fragment\n",
  "fragment.amber":"p #{Message}\n",
 }
 for name, content := range sources {
  if err := os.WriteFile(filepath.Join(dir,name),[]byte(content),0600); err != nil {t.Fatal(err)}
 }
 tpl,err := CompileFile(filepath.Join(dir,"leaf.amber"),Options{PrettyPrint:false})
 if err != nil {t.Fatal(err)}
 var out bytes.Buffer
 if err := tpl.Execute(&out,map[string]string{"Message":"hello&"}); err != nil {t.Fatal(err)}
 if strings.TrimSpace(out.String())!="<html><body><p>hello&amp;</p></body></html>" {t.Fatalf("got %q",out.String())}
 t.Log("OBSERVED inherited page imports fragment and replaces parent block")
}

type authorPresenter struct { Calls int }
func (p *authorPresenter) Label(v string) string { p.Calls++; return "label:"+v }
func TestExistingExpression(t *testing.T) {
 comp:=New(); comp.PrettyPrint=false
 if err:=comp.Parse("p #{Presenter.Label(index(Names, 1))}\n");err!=nil {t.Fatal(err)}
 tpl,err:=comp.CompileWithTemplate(template.New("existing"));if err!=nil {t.Fatal(err)}
 presenter:=&authorPresenter{}
 var out bytes.Buffer
 if err:=tpl.Execute(&out,map[string]interface{}{"Presenter":presenter,"Names":[]string{"zero","<one>"}});err!=nil {t.Fatal(err)}
 if strings.TrimSpace(out.String())!="<p>label:&lt;one&gt;</p>" || presenter.Calls!=1 {t.Fatalf("got %q calls=%d",out.String(),presenter.Calls)}
 t.Log("OBSERVED ordinary bound method and builtin index evaluate once")
}
