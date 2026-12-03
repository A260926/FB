package amqp091
import("bytes";"testing")
func TestReceiptProductionBaseline(t *testing.T){
 ch:=newChannel(nil,1); ch.confirming.Store(true)
 first:=ch.confirms.publish(); second:=ch.confirms.publish()
 if first.DeliveryTag!=1||second.DeliveryTag!=2{t.Fatal("sequence")}
 returned:=make(chan Return,1);ch.NotifyReturn(returned)
 msg:=&basicReturn{ReplyCode:312,ReplyText:"NO_ROUTE",Exchange:"events",RoutingKey:"missing"}
 msg.setContent(properties{MessageId:"same-id",Headers:Table{"witness":"second"}},[]byte("payload"))
 ch.dispatch(msg);r:=<-returned
 if r.MessageId!="same-id"||r.Headers["witness"]!="second"||string(r.Body)!="payload"{t.Fatal("return content")}
 returned<-Return{ReplyCode:999};ch.dispatch(msg);if (<-returned).ReplyCode!=999{t.Fatal("full listener behavior changed")};
 ch.dispatch(&basicAck{DeliveryTag:2})
 if !second.Wait(){t.Fatal("existing deferred confirmation reports ack even for a return")}
 select{case <-first.Done():t.Fatal("first confirmed early");default:}
 ch.dispatch(&basicAck{DeliveryTag:2,Multiple:true});if !first.Wait(){t.Fatal("multiple ack")}
 var wire bytes.Buffer;w:=writer{w:&wire};if err:=w.WriteFrame(&methodFrame{ChannelId:1,Method:&basicAck{DeliveryTag:2,Multiple:true}});err!=nil{t.Fatal(err)}
 rd:=reader{r:&wire};f,err:=rd.ReadFrame();if err!=nil{t.Fatal(err)};ack:=f.(*methodFrame).Method.(*basicAck)
 if ack.DeliveryTag!=2||!ack.Multiple{t.Fatal("wire ack")}
 t.Log("real return dispatch, independent deferred ack, multiple confirm, and wire encoding checked")
}
