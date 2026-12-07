package sockjs

import (
 "context"
 "io"
 "net/http"
 "net/http/httptest"
 "strings"
 "testing"
 "time"

 "github.com/gorilla/websocket"
)

func timeBoundContext(t *testing.T) context.Context {
 ctx,cancel:=context.WithTimeout(context.Background(),2*time.Second)
 t.Cleanup(cancel)
 return ctx
}

// These tests exercise existing behavior with default options only.
func authorOptions() Options {
 o := DefaultOptions
 o.HeartbeatDelay = 0
 o.DisconnectDelay = time.Second * 5
 return o
}
func authorPost(t *testing.T, url, body string) string {
 t.Helper()
 resp, err := http.Post(url, "application/json", strings.NewReader(body))
 if err != nil { t.Fatal(err) }
 defer resp.Body.Close()
 b, err := io.ReadAll(resp.Body)
 if err != nil { t.Fatal(err) }
 if resp.StatusCode != 200 && resp.StatusCode != 204 { t.Fatalf("status %d: %s",resp.StatusCode,b) }
 return string(b)
}
func authorSession(t *testing.T, ch <-chan Session) Session {
 t.Helper()
 select { case s := <-ch: return s; case <-time.After(2*time.Second): t.Fatal("application callback not invoked"); return Session{} }
}
func TestBaselineXHRRoundtrip(t *testing.T) {
 sessions := make(chan Session, 1)
 h := NewHandler("/echo", authorOptions(), func(s Session) { sessions<-s })
 srv := httptest.NewServer(h)
 defer srv.Close()
 if got := authorPost(t,srv.URL+"/echo/000/xhr-session/xhr",""); got!="o\n" { t.Fatalf("opening: %q",got) }
 s := authorSession(t,sessions)
 defer s.close()
 type result struct { msg string; err error }
 inbound:=make(chan result,1)
 ctx:=timeBoundContext(t)
 go func(){msg,err:=s.RecvCtx(ctx); inbound<-result{msg,err}}()
 authorPost(t,srv.URL+"/echo/000/xhr-session/xhr_send",`["inbound"]`)
 got:=<-inbound
 if got.err!=nil || got.msg!="inbound" { t.Fatalf("input %q, %v",got.msg,got.err) }
 if err:=s.Send("outbound"); err!=nil { t.Fatal(err) }
 // Wait for the original polling receiver's normal detachment before repolling.
 deadline:=time.Now().Add(time.Second)
 for { s.mux.RLock(); detached:=s.recv==nil; s.mux.RUnlock(); if detached {break}; if time.Now().After(deadline){t.Fatal("receiver not detached")}; time.Sleep(time.Millisecond) }
 if got:=authorPost(t,srv.URL+"/echo/000/xhr-session/xhr",""); got!="a[\"outbound\"]\n" { t.Fatalf("output: %q",got) }
}
func TestBaselineDefaultWebsocketIdentity(t *testing.T) {
 sessions:=make(chan Session,2)
 srv:=httptest.NewServer(NewHandler("/echo",authorOptions(),func(s Session){sessions<-s}))
 defer srv.Close()
 authorPost(t,srv.URL+"/echo/000/shared/xhr","")
 first:=authorSession(t,sessions); defer first.close()
 conn,_,err:=websocket.DefaultDialer.Dial("ws"+strings.TrimPrefix(srv.URL,"http")+"/echo/000/shared/websocket",nil)
 if err!=nil {t.Fatal(err)}
 defer conn.Close()
 if err:=conn.SetReadDeadline(time.Now().Add(2*time.Second));err!=nil{t.Fatal(err)}
 _,frame,err:=conn.ReadMessage()
 if err!=nil || string(frame)!="o" {t.Fatalf("opening: %q %v",frame,err)}
 second:=authorSession(t,sessions); defer second.close()
 if first.session==second.session || first.ID()!=second.ID() {t.Fatal("default transport identity changed")}
 if err:=second.Send("websocket-output");err!=nil{t.Fatal(err)}
 _,frame,err=conn.ReadMessage()
 if err!=nil || string(frame)!=`a["websocket-output"]` {t.Fatalf("output %q %v",frame,err)}
 if err:=conn.WriteJSON([]string{"websocket-input"});err!=nil{t.Fatal(err)}
 got,err:=second.RecvCtx(timeBoundContext(t))
 if err!=nil || got!="websocket-input"{t.Fatalf("input %q %v",got,err)}
}
