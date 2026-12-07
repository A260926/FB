package main
import("bytes";"fmt";"strings";"regexp";"github.com/eknkc/amber")
func render(s string)string{t,e:=amber.Compile(s,amber.Options{PrettyPrint:false});if e!=nil{panic(e)};var b bytes.Buffer;if e=t.Execute(&b,nil);e!=nil{panic(e)};return regexp.MustCompile(`>\s+<`).ReplaceAllString(strings.TrimSpace(b.String()),"><")}
func main(){s:=`$prefix = "outer"
mixin frame($title)
  $prefix = "inner"
  section
    yield content($title)
+frame("B")
  fill content($label)
    p #{$prefix + ":" + $label}
`;if got:=render(s);got!="<section><p>outer:B</p></section>"{panic(got)}
r:=`mixin countdown($n)
  if $n > 0
    span #{$n}
    +countdown($n - 1)
+countdown(3)
`;if got:=render(r);got!="<span>3</span><span>2</span><span>1</span>"{panic(got)};fmt.Println("AMBER_COMPONENT_CONSUMER=ok")}
