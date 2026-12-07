package main
import("bytes";"fmt";"strings";"github.com/eknkc/amber")
func main(){p,e:=amber.Compile("mixin item($x)\n  p #{$x}\n+item(\"safe\")",amber.Options{PrettyPrint:false});if e!=nil{panic(e)};var b bytes.Buffer;if e=p.Execute(&b,nil);e!=nil{panic(e)};if strings.TrimSpace(b.String())!="<p>safe</p>"{panic(b.String())};fmt.Println("AMBER_BASELINE=<p>safe</p>")}
