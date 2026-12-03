package main

import (
 "fmt"
 "log"
 "net"
 "net/http"
 "github.com/livefir/fir"
)
func main(){
 controller:=fir.NewController("support-normal",fir.WithDisableWebsocket())
 mux:=http.NewServeMux()
 mux.HandleFunc("/fir.js",func(w http.ResponseWriter,r *http.Request){http.ServeFile(w,r,"alpinejs-plugin/dist/fir.min.js")})
 mux.HandleFunc("/alpine.js",func(w http.ResponseWriter,r *http.Request){http.ServeFile(w,r,"task_support/static/alpine.min.js")})
 mux.Handle("/",controller.RouteFunc(func() fir.RouteOptions {return fir.RouteOptions{
  fir.ID("normal"),
  fir.Content("task_support/normalserver/page.html"),
  fir.OnLoad(func(ctx fir.RouteContext)error{
   theme:=ctx.Request().URL.Query().Get("theme");if theme==""{theme="plain"}
   return ctx.Data(map[string]any{"theme":theme,"num":3})
  }),
  fir.OnEvent("double",func(ctx fir.RouteContext)error{var req struct{Num int `json:"num"`};if err:=ctx.Bind(&req);err!=nil{return err};return ctx.KV("num",req.Num*2)}),
 }}))
 listener,err:=net.Listen("tcp","127.0.0.1:0");if err!=nil{log.Fatal(err)}
 fmt.Printf("NORMAL_SERVER http://%s\n",listener.Addr())
 log.Fatal(http.Serve(listener,mux))
}
