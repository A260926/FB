package amqp091

import (
 "bytes"
 "encoding/binary"
 "io"
 "testing"
 "time"
)

// Independent wire fixtures, not a second body storage implementation.
func authorFrame(kind byte, channel uint16, payload []byte) []byte {
 var b bytes.Buffer
 b.WriteByte(kind)
 _=binary.Write(&b,binary.BigEndian,channel)
 _=binary.Write(&b,binary.BigEndian,uint32(len(payload)))
 b.Write(payload);b.WriteByte(0xce)
 return b.Bytes()
}
func authorDeliver(channel uint16, consumer string, tag uint64) []byte {
 var p bytes.Buffer
 _=binary.Write(&p,binary.BigEndian,uint16(60))
 _=binary.Write(&p,binary.BigEndian,uint16(60))
 p.WriteByte(byte(len(consumer)));p.WriteString(consumer)
 _=binary.Write(&p,binary.BigEndian,tag)
 p.WriteByte(0)
 p.WriteByte(6);p.WriteString("events")
 p.WriteByte(3);p.WriteString("doc")
 return authorFrame(1,channel,p.Bytes())
}
func authorHeader(channel uint16,size uint64) []byte {
 var p bytes.Buffer
 _=binary.Write(&p,binary.BigEndian,uint16(60))
 _=binary.Write(&p,binary.BigEndian,uint16(0))
 _=binary.Write(&p,binary.BigEndian,size)
 _=binary.Write(&p,binary.BigEndian,uint16(0))
 return authorFrame(2,channel,p.Bytes())
}
func authorFeed(t *testing.T,c *Connection,wire []byte){
 t.Helper();r:=reader{r:bytes.NewReader(wire)}
 for {f,err:=r.ReadFrame();if err==io.EOF{return};if err!=nil{t.Fatal(err)};c.dispatchN(f)}
}
func authorConsumer(t *testing.T,c *Connection,id uint16,name string)(*Channel,<-chan Delivery){
 t.Helper();ch:=newChannel(c,id);c.channels[id]=ch
 out:=make(chan Delivery,2);ch.consumers.add(name,out,consumerConfig{Queue:"docs",Consumer:name})
 t.Cleanup(func(){ch.consumers.close()});return ch,out
}
func authorTake(t *testing.T,out <-chan Delivery)Delivery{
 t.Helper();select{case d:=<-out:return d;case <-time.After(3*time.Second):t.Fatal("delivery timeout");return Delivery{}}
}
func TestBaselineContentFrames(t *testing.T){
 c:=&Connection{Config:Config{FrameSize:4096},channels:make(map[uint16]*Channel)}
 _,out:=authorConsumer(t,c,1,"a")
 authorFeed(t,c,authorDeliver(1,"a",7));authorFeed(t,c,authorHeader(1,6))
 authorFeed(t,c,authorFrame(3,1,[]byte("ab")))
 select{case <-out:t.Fatal("exposed incomplete body");default:}
 authorFeed(t,c,authorFrame(3,1,[]byte("cdef")))
 d:=authorTake(t,out)
 if string(d.Body)!="abcdef" || d.DeliveryTag!=7 || d.Exchange!="events" || d.RoutingKey!="doc"{t.Fatalf("delivery=%#v",d)}
 t.Log("CONTENT_FRAMES complete=abcdef tag=7 incomplete_not_exposed=true")
}
func TestBaselineInterleavedChannels(t *testing.T){
 c:=&Connection{Config:Config{FrameSize:4096},channels:make(map[uint16]*Channel)}
 _,a:=authorConsumer(t,c,1,"a");_,b:=authorConsumer(t,c,2,"b")
 for _,w:=range [][]byte{authorDeliver(1,"a",1),authorHeader(1,4),authorDeliver(2,"b",1),authorHeader(2,3),authorFrame(3,1,[]byte("AA")),authorFrame(3,2,[]byte("bbb")),authorFrame(3,1,[]byte("aa"))}{authorFeed(t,c,w)}
 if got:=string(authorTake(t,b).Body);got!="bbb"{t.Fatal(got)}
 if got:=string(authorTake(t,a).Body);got!="AAaa"{t.Fatal(got)}
 authorFeed(t,c,authorDeliver(1,"a",2));authorFeed(t,c,authorHeader(1,0))
 if d:=authorTake(t,a);len(d.Body)!=0 || d.DeliveryTag!=2{t.Fatalf("empty next=%#v",d)}
 t.Log("INTERLEAVED_CHANNELS isolated=true next_empty_tag=2")
}
func TestBaselineHeapAssembly(t *testing.T){
 c:=&Connection{Config:Config{FrameSize:4096},channels:make(map[uint16]*Channel)}
 ch,out:=authorConsumer(t,c,1,"a")
 authorFeed(t,c,authorDeliver(1,"a",1));authorFeed(t,c,authorHeader(1,1<<20))
 chunk:=bytes.Repeat([]byte{'x'},2048)
 for i:=0;i<8;i++{authorFeed(t,c,authorFrame(3,1,chunk))}
 if len(ch.body)!=16384 || cap(ch.body)<=4096{t.Fatalf("heap len=%d cap=%d",len(ch.body),cap(ch.body))}
 select{case <-out:t.Fatal("partial body delivered");default:}
 t.Logf("HEAP_ASSEMBLY len=%d cap=%d declared=1048576 initial_hint_is_not_total_limit=true",len(ch.body),cap(ch.body))
}
