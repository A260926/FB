package main
import("bytes";"fmt";"strings";e "github.com/yuin/goldmark/v2/extension";"github.com/yuin/goldmark/v2/parser";"github.com/yuin/goldmark/v2/renderer/html")
func main(){s:=[]byte("A[^x] B[^x]\n\n[^x]: note\n");p:=parser.New(parser.WithExtensions(e.NewFootnoteParser()));r:=html.New(html.WithExtensions(e.NewFootnoteHTMLRenderer()));d:=p.Parse(s);var b bytes.Buffer;if err:=r.Render(&b,s,d);err!=nil{panic(err)};v:=b.String();if !strings.Contains(v,"note")||strings.Count(v,"footnote-ref")!=2{panic(v)};fmt.Println("GOLDMARK_BASELINE references=2 definition=note");fmt.Print(v)}
