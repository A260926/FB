package main

import (
 "fmt"
 "net/http"
 "net/http/httptest"
 "reflect"
 "goji.io"
 "goji.io/pat"
)

func main() {
 root, tenant, docs := goji.NewMux(), goji.SubMux(), goji.SubMux()
 var events []string
 mw := func(name string) func(http.Handler) http.Handler { return func(next http.Handler) http.Handler {
  return http.HandlerFunc(func(w http.ResponseWriter,r *http.Request) { events=append(events,name+">"); next.ServeHTTP(w,r); events=append(events,"<"+name) })
 }}
 root.Use(mw("root")); tenant.Use(mw("tenant")); docs.Use(mw("docs"))
 root.Handle(pat.New("/tenants/:tenant/*"),tenant)
 tenant.Handle(pat.New("/docs/*"),docs)
 hits:=0
 docs.HandleFunc(pat.Get("/:id"),func(w http.ResponseWriter,r *http.Request) {
  hits++
  if pat.Param(r,"tenant")!="acme" || pat.Param(r,"id")!="17" { panic("incorrect bindings") }
  w.WriteHeader(201); fmt.Fprint(w,"acme:17")
 })
 cases:=[]struct{method,path string; code int; hit int}{
  {"GET","/tenants/acme/docs/17",201,1},
  {"HEAD","/tenants/acme/docs/17",201,1},
  {"POST","/tenants/acme/docs/17",404,0},
  {"OPTIONS","/tenants/acme/docs/17",404,0},
  {"GET","/tenants/acme/unknown/17",404,0},
 }
 for _,tc:=range cases {
  events=nil; before:=hits
  rec:=httptest.NewRecorder(); req:=httptest.NewRequest(tc.method,tc.path,nil)
  root.ServeHTTP(rec,req)
  if rec.Code!=tc.code || hits-before!=tc.hit { panic(fmt.Sprintf("status/hits %d %d",rec.Code,hits-before)) }
  if tc.hit==1 && !reflect.DeepEqual(events,[]string{"root>","tenant>","docs>","<docs","<tenant","<root"}) { panic(fmt.Sprint(events)) }
  if tc.hit==1 && rec.Body.String()!="acme:17" { panic("body mismatch") }
  fmt.Printf("BASELINE method=%s path=%s status=%d hits=%d middleware=%d allow=%q\n",tc.method,tc.path,rec.Code,hits-before,len(events),rec.Header().Get("Allow"))
 }
 fmt.Println("BASELINE assertions=15 total_handler_hits=2 PASS")
}
