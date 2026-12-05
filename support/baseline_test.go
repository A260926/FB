package support_test

import (
 "bufio"
 "context"
 "fmt"
 "io"
 "net"
 "net/http"
 "net/http/httptest"
 "net/http/httptrace"
 "net/textproto"
 "reflect"
 "sync/atomic"
 "testing"
 "time"

 "github.com/elazarl/goproxy"
)

type recordingWriter struct { *httptest.ResponseRecorder; codes []int }
func (w *recordingWriter) WriteHeader(code int) {
 w.codes=append(w.codes,code)
 if code>=200 {w.ResponseRecorder.WriteHeader(code)}
}

func TestBaselineBaseline(t *testing.T) {
 var observed atomic.Int32
 request:=httptest.NewRequest("GET","http://origin.test/page",nil)
 request=request.WithContext(httptrace.WithClientTrace(request.Context(),&httptrace.ClientTrace{Got1xxResponse:func(code int, header textproto.MIMEHeader) error {
  if code==103 && len(header.Values("Link"))>0 {observed.Add(1)}
  return nil
 }}))
 upstreamDone:=make(chan error,1)
 proxy:=goproxy.NewProxyHttpServer()
 proxy.Tr=&http.Transport{DisableKeepAlives:true,DialContext:func(ctx context.Context,network,address string)(net.Conn,error){
  client,server:=net.Pipe()
  _=client.SetDeadline(time.Now().Add(10*time.Second));_=server.SetDeadline(time.Now().Add(10*time.Second))
  go func(){
   defer server.Close()
   req,err:=http.ReadRequest(bufio.NewReader(server));if err!=nil {upstreamDone<-err;return};_=req.Body.Close()
   _,err=io.WriteString(server,"HTTP/1.1 103 Early Hints\r\nLink: </a.css>; rel=preload\r\n\r\nHTTP/1.1 103 Early Hints\r\nLink: </b.js>; rel=preload\r\n\r\nHTTP/1.1 200 OK\r\nContent-Length: 2\r\nContent-Type: text/plain\r\nX-Final: yes\r\n\r\n42")
   upstreamDone<-err
  }()
  return client,nil
 }}
 defer proxy.Tr.CloseIdleConnections()
 filters:=0
 proxy.OnResponse().DoFunc(func(response *http.Response,ctx *goproxy.ProxyCtx)*http.Response{filters++;return response})
 writer:=&recordingWriter{ResponseRecorder:httptest.NewRecorder()}
 proxy.ServeHTTP(writer,request)
 if err:=<-upstreamDone;err!=nil {t.Fatal(err)}
 if writer.Code!=200 || writer.Body.String()!="42" || writer.Header().Get("X-Final")!="yes" {t.Fatalf("final: %d %q %#v",writer.Code,writer.Body.String(),writer.Header())}
 if filters!=1 || observed.Load()!=2 || !reflect.DeepEqual(writer.codes,[]int{200}) {t.Fatalf("filters=%d upstream=%d statuses=%v",filters,observed.Load(),writer.codes)}
 if _,exists:=reflect.TypeOf(*proxy).FieldByName("ForwardInformationalResponses");exists {t.Fatal("selected missing capability already exists")}
 fmt.Println("PROXY_BASELINE value=42 upstream_hints=2 downstream_hints=0 final_filters=1")
}
