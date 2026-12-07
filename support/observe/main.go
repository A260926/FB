package main
import (
 "fmt"
 "net/http"
 "net/http/httptest"
 router "github.com/vardius/gorouter/v5"
)
func main(){
 r:=router.New()
 r.GET("/files/{name}",func(w http.ResponseWriter,q *http.Request){fmt.Fprintf(w,"single:%s",q.PathValue("name"))})
 r.GET("/files/{left}/{right}",func(w http.ResponseWriter,q *http.Request){fmt.Fprintf(w,"nested:%s:%s",q.PathValue("left"),q.PathValue("right"))})
 q:=httptest.NewRequest("GET","/files/a%2Fb",nil);w:=httptest.NewRecorder();r.ServeHTTP(w,q)
 if w.Code!=200 || w.Body.String()!="nested:a:b" {panic(fmt.Sprintf("unexpected fixed upstream result %d %q",w.Code,w.Body.String()))}
 fmt.Printf("OBS legacy encoded-slash=%s Path=%s RawPath=%s\n",w.Body.String(),q.URL.Path,q.URL.RawPath)
}
