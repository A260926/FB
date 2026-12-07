package jsonrpc2_test

import (
 "encoding/json"
 "fmt"
 "net"
 "net/rpc"
 "sort"
 "testing"
 "time"

 "github.com/powerman/rpc-codec/jsonrpc2"
)

type AuthorArithmetic struct{}
type AuthorNumbers struct { A, B int }
func (*AuthorArithmetic) Add(v AuthorNumbers, result *int) error { *result=v.A+v.B; return nil }
func (*AuthorArithmetic) Fail(v AuthorNumbers, result *int) error { return fmt.Errorf("business failure") }

func authorPair(t *testing.T) (net.Conn, net.Conn, *rpc.Server) {
 t.Helper()
 a,b:=net.Pipe()
 deadline:=time.Now().Add(5*time.Second)
 a.SetDeadline(deadline); b.SetDeadline(deadline)
 s:=rpc.NewServer()
 if err:=s.RegisterName("Arithmetic",new(AuthorArithmetic)); err!=nil { t.Fatal(err) }
 t.Cleanup(func(){a.Close();b.Close()})
 return a,b,s
}

func TestBaselineBaselineSingleAndBatch(t *testing.T) {
 a,b,s:=authorPair(t)
 go s.ServeCodec(jsonrpc2.NewServerCodec(b,s))
 c:=jsonrpc2.NewClient(a)
 var sum int
 if err:=c.Call("Arithmetic.Add",AuthorNumbers{19,23},&sum); err!=nil || sum!=42 {t.Fatalf("sum=%d error=%v",sum,err)}
 if err:=c.Call("Arithmetic.Fail",AuthorNumbers{},&sum); err==nil {t.Fatal("missing business error")}
 if err:=c.Call("Arithmetic.Add",AuthorNumbers{3,4},&sum);err!=nil || sum!=7 {t.Fatalf("continuation=%d error=%v",sum,err)}
 c.Close()
 a,b,s=authorPair(t)
 go s.ServeCodec(jsonrpc2.NewServerCodec(b,s))
 request:=`[{"jsonrpc":"2.0","method":"Arithmetic.Add","params":{"A":8,"B":9},"id":"job"},{"jsonrpc":"2.0","method":"Arithmetic.Add","params":{"A":20,"B":22},"id":0},{"jsonrpc":"2.0","method":"Arithmetic.Add","params":{"A":1,"B":1}}]`
 if err:=json.NewEncoder(a).Encode(json.RawMessage(request));err!=nil {t.Fatal(err)}
 var replies []struct { ID json.RawMessage `json:"id"`; Result int `json:"result"`; Error any `json:"error"` }
 if err:=json.NewDecoder(a).Decode(&replies);err!=nil {t.Fatal(err)}
 if len(replies)!=2 {t.Fatalf("responses=%d",len(replies))}
 ids:=map[string]int{}
 sums:=[]int{}
 for _,r:=range replies {if r.Error!=nil {t.Fatal(r.Error)};ids[string(r.ID)]=r.Result;sums=append(sums,r.Result)}
 sort.Ints(sums)
 if ids[`"job"`]!=17 || ids["0"]!=42 {t.Fatalf("replies=%v",replies)}
 t.Logf("PRODUCTION single_sum=42 after_error=7 batch_count=%d batch_sums=%v notification_responses=0",len(replies),sums)
}
