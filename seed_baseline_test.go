package gorouter_test

import (
 "fmt"
 "net/http"
 "net/http/httptest"
 "testing"
 gorouter "github.com/vardius/gorouter/v5"
)
func TestSeedPriorityAndAllow(t *testing.T) {
 r:=gorouter.New()
 r.GET("/docs/new",func(w http.ResponseWriter,_ *http.Request){fmt.Fprint(w,"static")})
 r.GET("/docs/{name}",func(w http.ResponseWriter,q *http.Request){fmt.Fprint(w,q.PathValue("name"))})
 r.POST("/docs/{name}",func(w http.ResponseWriter,_ *http.Request){fmt.Fprint(w,"post")})
 for _,c:=range []struct{method,path string; code int; body,allow string}{
  {"GET","/docs/new",200,"static",""},
  {"GET","/docs/guide",200,"guide",""},
  {"DELETE","/docs/guide",405,"Method Not Allowed\n","GET, POST, OPTIONS"},
 } {
  q:=httptest.NewRequest(c.method,c.path,nil);w:=httptest.NewRecorder();r.ServeHTTP(w,q)
  if w.Code!=c.code || w.Body.String()!=c.body || w.Header().Get("Allow")!=c.allow { t.Fatalf("%s %s: %d %q %q",c.method,c.path,w.Code,w.Body.String(),w.Header().Get("Allow")) }
 }
 t.Log("OBS priority=static,param allow=GET, POST, OPTIONS")
}
func TestSeedNestedMount(t *testing.T) {
 child:=gorouter.New()
 child.GET("/{name}",func(w http.ResponseWriter,q *http.Request){fmt.Fprintf(w,"%s:%s:%s",q.PathValue("tenant"),q.PathValue("name"),q.URL.Path)})
 middle:=gorouter.New();middle.Mount("/files",child)
 outer:=gorouter.New();outer.Mount("/org/{tenant}",middle)
 q:=httptest.NewRequest("GET","/org/acme/files/report.txt?q=keep",nil);w:=httptest.NewRecorder();outer.ServeHTTP(w,q)
 if w.Code!=200 || w.Body.String()!="acme:report.txt:/report.txt" || q.URL.Path!="/org/acme/files/report.txt" || q.URL.RawQuery!="q=keep" {t.Fatalf("got %d %q path=%q",w.Code,w.Body.String(),q.URL.Path)}
 t.Log("OBS mount=acme:report.txt:/report.txt caller-path-preserved")
}
