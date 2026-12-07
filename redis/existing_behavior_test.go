package redis_test

import (
 "bufio"
 "bytes"
 "io"
 "net"
 "reflect"
 "strings"
 "testing"
 "time"

 "github.com/gomodule/redigo/redis"
)

func authorConn(t *testing.T, commands, replies string) (redis.Conn, <-chan error) {
 t.Helper()
 client, peer := net.Pipe()
 _ = client.SetDeadline(time.Now().Add(5*time.Second))
 _ = peer.SetDeadline(time.Now().Add(5*time.Second))
 done:=make(chan error,1)
 go func(){
  defer peer.Close()
  request:=make([]byte,len(commands))
  if _,err:=io.ReadFull(bufio.NewReader(peer),request);err!=nil {done<-err;return}
  if !bytes.Equal(request,[]byte(commands)){done<-&authorWireError{};return}
  _,err:=io.WriteString(peer,replies);done<-err
 }()
 c:=redis.NewConn(client,5*time.Second,5*time.Second)
 t.Cleanup(func(){_ = c.Close()})
 return c,done
}
type authorWireError struct{}
func (*authorWireError) Error()string{return "request bytes differ from fixed RESP2 fixture"}

func TestBaselinePipeline(t *testing.T){
 wire:="*2\r\n$4\r\nECHO\r\n$3\r\none\r\n*2\r\n$4\r\nECHO\r\n$3\r\ntwo\r\n"
 c,done:=authorConn(t,wire,"$3\r\none\r\n$3\r\ntwo\r\n")
 if err:=c.Send("ECHO","one");err!=nil{t.Fatal(err)}
 if err:=c.Send("ECHO","two");err!=nil{t.Fatal(err)}
 got,err:=c.Do("");if err!=nil{t.Fatal(err)}
 want:=[]interface{}{[]byte("one"),[]byte("two")}
 if !reflect.DeepEqual(got,want){t.Fatalf("got %#v want %#v",got,want)}
 if err:=<-done;err!=nil{t.Fatal(err)}
 t.Log("RESP2_PIPELINE ordered=one,two drain=2")
}
func TestBaselineErrorDrain(t *testing.T){
 wire:="*1\r\n$3\r\nBAD\r\n*1\r\n$4\r\nPING\r\n"
 c,done:=authorConn(t,wire,"-ERR first\r\n+PONG\r\n")
 if err:=c.Send("BAD");err!=nil{t.Fatal(err)}
 got,err:=c.Do("PING")
 if got!="PONG" || err!=redis.Error("ERR first"){t.Fatalf("reply=%#v err=%v",got,err)}
 if err:=<-done;err!=nil{t.Fatal(err)}
 t.Log("RESP2_DO preserves first error and consumes final reply")
}
func TestBaselineRESP3Rejected(t *testing.T){
 c,done:=authorConn(t,"*2\r\n$5\r\nHELLO\r\n$1\r\n3\r\n","%1\r\n+proto\r\n:3\r\n")
 _,err:=c.Do("HELLO",3)
 if err==nil || !strings.Contains(err.Error(),"unexpected response line") || c.Err()==nil{t.Fatalf("err=%v terminal=%v",err,c.Err())}
 // The production parser closes the connection at the first unsupported prefix;
 // the peer may therefore see a closed pipe while writing the remainder.
 <-done
 t.Log("RESP3_MAP currently rejected; no new RESP3 behavior implemented")
}
