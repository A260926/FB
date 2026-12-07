package app

import (
 "encoding/json"
 "net/http"
 "time"
 _ "embed"
)

//go:embed index.html
var page []byte

func Handler(c *Catalog) http.Handler {
 mux:=http.NewServeMux()
 mux.HandleFunc("/",func(w http.ResponseWriter,r *http.Request){
  if r.URL.Path!="/"{http.NotFound(w,r);return}
  w.Header().Set("Content-Type","text/html; charset=utf-8");w.Write(page)
 })
 mux.HandleFunc("/api/agenda",func(w http.ResponseWriter,r *http.Request){
  from,e:=time.Parse(time.RFC3339,r.URL.Query().Get("from"));to,f:=time.Parse(time.RFC3339,r.URL.Query().Get("to"))
  if e!=nil||f!=nil{http.Error(w,"invalid time",400);return}
  rows,err:=c.Agenda(r.URL.Query().Get("person"),from,to)
  if err!=nil{http.Error(w,err.Error(),400);return}
  w.Header().Set("Content-Type","application/json");json.NewEncoder(w).Encode(rows)
 })
 mux.HandleFunc("/api/suggestions",handleSuggestions(c))
 mux.HandleFunc("/api/options",handleOptions(c))
 return mux
}
