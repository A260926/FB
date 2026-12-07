package handlers

import (
 "bytes"
 "compress/flate"
 "compress/gzip"
 "io"
 "net/http"
 "net/http/httptest"
 "os"
 "strings"
 "testing"
)
func TestExistingCompression(t *testing.T) {
 payload,err:=os.ReadFile("fixtures/segments.txt"); if err!=nil {t.Fatal(err)}
 for _,encoding:=range []string{"gzip","deflate","identity"} {
  t.Run(encoding,func(t *testing.T){
   h:=CompressHandler(http.HandlerFunc(func(w http.ResponseWriter,r *http.Request){
    _,_=w.Write(payload[:12]);w.(http.Flusher).Flush();_,_=io.Copy(w,strings.NewReader(string(payload[12:])))
   }))
   r:=httptest.NewRequest("GET","/download",nil);r.Header.Set("Accept-Encoding",encoding);w:=httptest.NewRecorder();h.ServeHTTP(w,r)
   var reader io.ReadCloser
   switch encoding {case "gzip":reader,err=gzip.NewReader(w.Body);case "deflate":reader=flate.NewReader(w.Body);default:reader=io.NopCloser(w.Body)}
   if err!=nil {t.Fatal(err)}; got,e:=io.ReadAll(reader);if e!=nil {t.Fatal(e)};reader.Close()
   if !bytes.Equal(got,payload)||w.Code!=200 {t.Fatalf("code=%d body=%q",w.Code,got)}
   if !strings.Contains(w.Header().Get("Vary"),"Accept-Encoding"){t.Fatal("missing vary")}
   t.Logf("EXISTING encoding=%s decoded=%d status=%d",encoding,len(got),w.Code)
  })
 }
}
