package websocket
import("bytes";"fmt";"io";"strings";"testing")
func TestBaselineBaseline(t *testing.T){
 payload:=[]byte(strings.Repeat("alpha-beta-",128));var wire bytes.Buffer
 w:=newTestConn(nil,&wire,true);w.newCompressionWriter=compressNoContextTakeover
 for _,kind:=range []int{TextMessage,BinaryMessage}{if err:=w.WriteMessage(kind,payload);err!=nil{t.Fatal(err)}}
 if wire.Len()==0||wire.Bytes()[0]&0x40==0{t.Fatal("compressed frame RSV1 missing")}
 r:=newTestConn(bytes.NewReader(wire.Bytes()),io.Discard,false);r.newDecompressionReader=decompressNoContextTakeover
 total:=0
 for _,want:=range []int{TextMessage,BinaryMessage}{kind,got,err:=r.ReadMessage();if err!=nil||kind!=want||!bytes.Equal(got,payload){t.Fatalf("read kind=%d len=%d err=%v",kind,len(got),err)};total+=len(got)}
 var pw bytes.Buffer;pc:=newTestConn(nil,&pw,true);pc.newCompressionWriter=compressNoContextTakeover
 pm,err:=NewPreparedMessage(BinaryMessage,payload);if err!=nil{t.Fatal(err)};if err=pc.WritePreparedMessage(pm);err!=nil{t.Fatal(err)}
 pr:=newTestConn(bytes.NewReader(pw.Bytes()),io.Discard,false);pr.newDecompressionReader=decompressNoContextTakeover
 kind,got,err:=pr.ReadMessage();if err!=nil||kind!=BinaryMessage||!bytes.Equal(got,payload){t.Fatal("prepared message normal path",err)}
 if total!=2816{t.Fatal(total)}
 fmt.Printf("BASELINE compressed_messages=2 decoded_bytes=%d rsv1=1 prepared=1\n",total)
}
