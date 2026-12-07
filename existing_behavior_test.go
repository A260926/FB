package mail_test

import (
 "bytes"
 "encoding/base64"
 "fmt"
 "io"
 "mime"
 "mime/multipart"
 "mime/quotedprintable"
 "net/mail"
 "strings"
 "testing"

 gomail "gopkg.in/mail.v2"
)

type observedPart struct { media, cte, cid string; body []byte; children []*observedPart }
func readObserved(t *testing.T, h map[string][]string, r io.Reader) *observedPart {
 t.Helper()
 get:=func(k string) string {if len(h[k])>0{return h[k][0]};return ""}
 mt,params,err:=mime.ParseMediaType(get("Content-Type"));if err!=nil{t.Fatal(err)}
 p:=&observedPart{media:mt,cte:get("Content-Transfer-Encoding"),cid:get("Content-Id")}
 if strings.HasPrefix(mt,"multipart/") {
  if params["boundary"]==""{t.Fatal("missing boundary")}
  mr:=multipart.NewReader(r,params["boundary"])
  for {child,err:=mr.NextRawPart();if err==io.EOF{break};if err!=nil{t.Fatal(err)};p.children=append(p.children,readObserved(t,child.Header,child))}
 } else {
  switch p.cte {case "base64":r=base64.NewDecoder(base64.StdEncoding,r);case "quoted-printable":r=quotedprintable.NewReader(r)}
  p.body,err=io.ReadAll(r);if err!=nil{t.Fatal(err)}
 }
 return p
}
func observe(t *testing.T,m *gomail.Message)*observedPart{
 t.Helper();var out bytes.Buffer
 _,err:=m.WriteTo(&out);if err!=nil{t.Fatalf("WriteTo err=%v",err)}
 msg,err:=mail.ReadMessage(bytes.NewReader(out.Bytes()));if err!=nil{t.Fatal(err)}
 return readObserved(t,msg.Header,msg.Body)
}
func TestBaselinePlainAndAlternative(t *testing.T){
 m:=gomail.NewMessage();m.SetBody("text/plain","你好邮件\r\n")
 p:=observe(t,m);if p.media!="text/plain"||string(p.body)!="你好邮件\r\n"||p.cte!="quoted-printable"{t.Fatalf("unexpected plain %+v",p)}
 fmt.Println("OBS plain quoted-printable decoded UTF-8 exact")
 m.AddAlternative("text/html","<p>你好邮件</p>",gomail.SetPartEncoding(gomail.Base64))
 p=observe(t,m);if p.media!="multipart/alternative"||len(p.children)!=2||p.children[1].cte!="base64"||string(p.children[1].body)!="<p>你好邮件</p>"{t.Fatal("alternative content mismatch")}
 fmt.Println("OBS alternative order plain,html; leaf base64 decoded exact")
}
func TestBaselineMixedAndGlobalRelated(t *testing.T){
 m:=gomail.NewMessage();m.SetBody("text/plain","plain");m.AddAlternative("text/html","<img src=\"cid:logo\">")
 image:=[]byte{0,1,2,128,255};pdf:=[]byte{37,80,68,70,0,255}
 m.EmbedReader("logo.bin",bytes.NewReader(image),gomail.SetHeader(map[string][]string{"Content-ID":{"<logo>"}}))
 m.AttachReader("report.bin",bytes.NewReader(pdf))
 p:=observe(t,m)
 if p.media!="multipart/mixed"||len(p.children)!=2{t.Fatal("mixed mismatch")}
 rel:=p.children[0];if rel.media!="multipart/related"||len(rel.children)!=2||rel.children[0].media!="multipart/alternative"{t.Fatal("global related shape mismatch")}
 if !bytes.Equal(rel.children[1].body,image)||!bytes.Equal(p.children[1].body,pdf){t.Fatal("binary mismatch")}
 fmt.Println("OBS legacy tree mixed(related(alternative(plain,html),image),attachment); binary bytes exact")
 fmt.Println("OBS observed legacy related wraps all alternatives")
}
