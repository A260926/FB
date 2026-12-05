package main

import (
 "fmt"
 "net/http"
 "net/http/httptest"
 "github.com/uptrace/bunrouter"
)

func main() {
 r:=bunrouter.New()
 hits:=0
 middleware:=func(next bunrouter.HandlerFunc) bunrouter.HandlerFunc { return func(w http.ResponseWriter,req bunrouter.Request) error {
  hits++; return next(w,req)
 }}
 g:=r.NewGroup("/api",bunrouter.Use(middleware))
 g.POST("/items/:id",func(w http.ResponseWriter,req bunrouter.Request) error {
  if req.Param("id")!="17" || req.Route()!="/api/items/:id" { panic("route/params") }
  w.WriteHeader(202); fmt.Fprint(w,"json:17"); return nil
 })
 for _,ct:=range []string{"application/json","application/xml"} {
  before:=hits
  rec:=httptest.NewRecorder(); req:=httptest.NewRequest("POST","/api/items/17",nil)
  req.Header.Set("Content-Type",ct);req.Header.Set("Accept","text/plain")
  r.ServeHTTP(rec,req)
  if rec.Code!=202 || rec.Body.String()!="json:17" || hits-before!=1 { panic("dispatch") }
  fmt.Printf("BASELINE content_type=%s accept=text/plain status=%d middleware=%d body=%s\n",ct,rec.Code,hits-before,rec.Body.String())
 }
 rec:=httptest.NewRecorder();r.ServeHTTP(rec,httptest.NewRequest("GET","/api/items/17",nil))
 if rec.Code!=405 {panic("405 regression")}; fmt.Printf("BASELINE wrong_method=%d\n",rec.Code)
 blocked:=false
 func(){defer func(){if recover()!=nil { blocked=true }}();g.POST("/items/:other",func(w http.ResponseWriter,r bunrouter.Request)error{return nil})}()
 if !blocked {panic("duplicate registration unexpectedly supported")}
 rec=httptest.NewRecorder();r.ServeHTTP(rec,httptest.NewRequest("POST","/api/items/17",nil))
 if rec.Code!=202 || rec.Body.String()!="json:17" {panic("original route changed")}
 fmt.Printf("BASELINE duplicate_blocked=%t preserved_status=%d PASS\n",blocked,rec.Code)
}
