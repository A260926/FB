// This is a caller contract, not a pool implementation.
package main
import (
 "bytes"
 "compress/gzip"
 "context"
 "encoding/json"
 "fmt"
 "io"
 "net/http"
 "net/http/httptest"
 "os"
 "runtime"
 "time"
 handlers "github.com/gorilla/handlers"
)
func must(ok bool, s string) {if !ok {panic(s)}}
func await(f func()bool) {d:=time.Now().Add(4*time.Second);for !f(){if time.Now().After(d){panic("barrier timeout")};runtime.Gosched()}}
func main(){
 pool,err:=handlers.NewCompressionPool(1,1);if err!=nil{panic(err)}
 entered:=make(chan string,4);release:=make(chan struct{})
 app:=http.HandlerFunc(func(w http.ResponseWriter,r *http.Request){entered<-r.URL.Path;if r.URL.Path=="/a"{<-release};_,_=io.WriteString(w,r.URL.Path)})
 h:=pool.Handler(app,gzip.BestSpeed)
 call:=func(name string,ctx context.Context)(*httptest.ResponseRecorder,chan struct{}){
  w:=httptest.NewRecorder();r:=httptest.NewRequest("GET",name,nil).WithContext(ctx);r.Header.Set("Accept-Encoding","gzip");done:=make(chan struct{});go func(){defer close(done);h.ServeHTTP(w,r)}();return w,done
 }
 a,ad:=call("/a",context.Background());must(<-entered=="/a","first application")
 cancelCtx,cancel:=context.WithCancel(context.Background());b,bd:=call("/b",cancelCtx);await(func()bool{return pool.Stats().Waiting==1})
 c,cd:=call("/c",context.Background());await(func()bool{return pool.Stats().Waiting==2})
 cancel();await(func()bool{select{case <-bd:return true;default:return false}})
 must(b.Body.Len()==0 && len(b.Header())==0,"cancelled waiter wrote response")
 must(pool.Stats().Active==1 && pool.Stats().Waiting==1,"cancel leaked lease")
 close(release);await(func()bool{select{case <-ad:return true;default:return false}});await(func()bool{select{case <-cd:return true;default:return false}})
 must(<-entered=="/c","cancelled app executed")
 for _,pair:=range []struct{w *httptest.ResponseRecorder;want string}{{a,"/a"},{c,"/c"}}{z,e:=gzip.NewReader(bytes.NewReader(pair.w.Body.Bytes()));if e!=nil{panic(e)};body,e:=io.ReadAll(z);if e!=nil{panic(e)};z.Close();must(string(body)==pair.want,"cross response state")}
 s:=pool.Stats();must(s.Active==0&&s.Waiting==0&&s.Idle==1&&s.Created==1&&s.Reused==1,"unexpected pool accounting")
 raw,e:=json.Marshal(s);if e!=nil{panic(e)};if e=os.WriteFile("out/pool-report.json",raw,0600);e!=nil{panic(e)}
 fmt.Printf("POOL_CONSUMER cancelled=1 decoded=2 stats=%s\n",raw)
}
