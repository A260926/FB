package handlers

import (
 "bytes"
 "compress/flate"
 "compress/gzip"
 "errors"
 "fmt"
 "io"
 "net/http"
 "net/http/httptest"
 "testing"
)

// This writer offers ReaderFrom, so httpsnoop must preserve and hook that path.
type authorWire struct { *httptest.ResponseRecorder }
func (w *authorWire) ReadFrom(r io.Reader) (int64,error) { return io.Copy(w.ResponseRecorder, r) }
type authorReadOnly struct { io.Reader }

func TestExisting(t *testing.T) {
 payload:=[]byte("first:alpha\nsecond:beta\nthird:gamma\n")
 for _,coding:=range []string{"gzip","deflate","identity"} {
  for _,outerLog:=range []bool{true,false} {
   t.Run(fmt.Sprintf("%s/logOuter=%t",coding,outerLog),func(t *testing.T){
    wire:=&authorWire{httptest.NewRecorder()}; calls:=0
    app:=http.HandlerFunc(func(w http.ResponseWriter,r *http.Request){
     w.Header().Set("Content-Type","text/plain")
     if _,ok:=w.(io.ReaderFrom);!ok {t.Fatal("lost ReaderFrom")}
     if _,err:=w.Write(payload[:12]);err!=nil {t.Fatal(err)}
     w.(http.Flusher).Flush()
     if n,err:=io.Copy(w,authorReadOnly{bytes.NewReader(payload[12:])});err!=nil || n!=int64(len(payload)-12){t.Fatalf("copy %d %v",n,err)}
    })
    formatter:=func(_ io.Writer,p LogFormatterParams){calls++;if p.StatusCode!=200 {t.Fatal(p.StatusCode)}}
    var h http.Handler
    if outerLog {h=CustomLoggingHandler(io.Discard,CompressHandler(app),formatter)} else {h=CompressHandler(CustomLoggingHandler(io.Discard,app,formatter))}
    req:=httptest.NewRequest("GET","http://example.test/download",nil)
    if coding!="identity" {req.Header.Set("Accept-Encoding",coding)}
    h.ServeHTTP(wire,req)
    var decoded io.Reader=bytes.NewReader(wire.Body.Bytes())
    if coding=="gzip" {r,e:=gzip.NewReader(decoded);if e!=nil {t.Fatal(e)};defer r.Close();decoded=r}
    if coding=="deflate" {r:=flate.NewReader(decoded);defer r.Close();decoded=r}
    got,e:=io.ReadAll(decoded);if e!=nil || !bytes.Equal(got,payload){t.Fatalf("entity=%q err=%v",got,e)}
    if calls!=1 {t.Fatal("formatter calls",calls)}
    expected:=coding;if coding=="identity" {expected=""}
    if wire.Header().Get("Content-Encoding")!=expected {t.Fatal(wire.Header())}
    t.Logf("EXISTING_CHAIN_ASSERT coding=%s outerLog=%t bytes=%d",coding,outerLog,wire.Body.Len())
   })
  }
 }
}

type authorTailFailure struct {
 *authorWire
 fail bool
 failures int
}
func (w *authorTailFailure) Write(b []byte)(int,error){
 if w.fail {w.failures++;return 0,io.ErrClosedPipe}
 return w.authorWire.Write(b)
}
func TestExistingTailFixture(t *testing.T){
 for _,outer:=range []bool{true,false}{
  wire:=&authorTailFailure{authorWire:&authorWire{httptest.NewRecorder()}}
  calls:=0
  app:=http.HandlerFunc(func(w http.ResponseWriter,r *http.Request){
   if _,e:=w.Write([]byte("tail-fixture"));e!=nil {t.Fatal(e)}
   w.(http.Flusher).Flush()
   wire.fail=true
  })
  f:=func(_ io.Writer,p LogFormatterParams){calls++}
  var h http.Handler
  if outer {h=CustomLoggingHandler(io.Discard,CompressHandler(app),f)} else {h=CompressHandler(CustomLoggingHandler(io.Discard,app,f))}
  r:=httptest.NewRequest("GET","http://example.test/tail",nil);r.Header.Set("Accept-Encoding","gzip")
  h.ServeHTTP(wire,r)
  if calls!=1||wire.failures==0 {t.Fatalf("calls=%d failures=%d",calls,wire.failures)}
  zr,e:=gzip.NewReader(bytes.NewReader(wire.Body.Bytes()));if e!=nil {t.Fatal(e)}
  _,e=io.ReadAll(zr);zr.Close()
  if !errors.Is(e,io.ErrUnexpectedEOF){t.Fatalf("expected truncated tail, got %v",e)}
  t.Logf("EXISTING_TAIL_FAILURE_ASSERT outerLog=%t failedWrites=%d",outer,wire.failures)
 }
}
