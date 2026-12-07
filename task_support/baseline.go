package main
import (
 "encoding/json"
 "fmt"
 "net/http/httptest"
 "strings"
 routing "github.com/go-ozzo/ozzo-routing/v2"
 "github.com/go-ozzo/ozzo-routing/v2/content"
 "github.com/go-ozzo/ozzo-routing/v2/fault"
)
type item struct { Name string `json:"name" xml:"name"` }
func must(ok bool, why string) {if !ok {panic(why)}}
func main(){
 r:=routing.New()
 r.Use(content.TypeNegotiator(content.JSON,content.XML))
 r.Get("/item",func(c *routing.Context)error{return c.Write(item{"board"})})
 for _,accept:=range []string{content.JSON,content.XML}{
  w:=httptest.NewRecorder();req:=httptest.NewRequest("GET","/item",nil);req.Header.Set("Accept",accept);r.ServeHTTP(w,req)
  must(w.Code==200,"normal status");must(strings.HasPrefix(w.Header().Get("Content-Type"),accept),"normal type")
  if accept==content.JSON {var v item;must(json.Unmarshal(w.Body.Bytes(),&v)==nil&&v.Name=="board","json body")}else{must(strings.Contains(w.Body.String(),"<name>board</name>"),"xml body")}
 }
 fmt.Println("BASELINE normal JSON/XML via Router.ServeHTTP PASS")
 req:=httptest.NewRequest("GET","/item",nil);req.Header.Set("Accept","image/png")
 must(content.NegotiateContentType(req,[]string{content.JSON,content.XML},content.JSON)==content.JSON,"legacy fallback")
 fmt.Println("GAP unacceptable Accept currently falls back to JSON")
 r2:=routing.New();r2.Use(fault.ErrorHandler(nil),content.TypeNegotiator(content.JSON))
 r2.Get("/partial",func(c *routing.Context)error{if err:=c.WriteWithStatus(item{"old"},201);err!=nil{return err};return routing.NewHTTPError(422,"bad")})
 w:=httptest.NewRecorder();r2.ServeHTTP(w,httptest.NewRequest("GET","/partial",nil))
 must(w.Code==201,"legacy early status");must(strings.Contains(w.Body.String(),`"name":"old"`)&&strings.Contains(w.Body.String(),`"message":"bad"`),"legacy concatenation")
 fmt.Println("GAP legacy partial response status=201 contains success and error JSON")
}
