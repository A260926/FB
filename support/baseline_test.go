package support_test

import (
 "bytes"
 "crypto/hmac"
 "crypto/sha256"
 "encoding/base64"
 "fmt"
 "net/http/httptest"
 "strconv"
 "testing"
 "time"

 "github.com/gorilla/sessions"
 "github.com/gorilla/securecookie"
)

func timestamp(t *testing.T, value string) int64 {
 t.Helper()
 raw, err := base64.URLEncoding.DecodeString(value); if err != nil { t.Fatal(err) }
 n, err := strconv.ParseInt(string(bytes.SplitN(raw, []byte("|"), 3)[0]), 10, 64); if err != nil {t.Fatal(err)}
 return n
}

func TestBaselineBaseline(t *testing.T) {
 oldKey := bytes.Repeat([]byte{0x34},32); newKey := bytes.Repeat([]byte{0x56},32)
 old := securecookie.New(oldKey,nil).MaxAge(600)
 value,err := old.Encode("sid", map[interface{}]interface{}{"count":7}); if err != nil {t.Fatal(err)}
 raw,err := base64.URLEncoding.DecodeString(value);if err != nil {t.Fatal(err)}
 pieces:=bytes.SplitN(raw,[]byte("|"),3)
 issued:=time.Now().Unix()-90
 prefix:=[]byte(fmt.Sprintf("%d|%s",issued,pieces[1]))
 mac:=hmac.New(sha256.New,oldKey);mac.Write(append([]byte("sid|"),prefix...))
 fixture:=base64.URLEncoding.EncodeToString(append(append(prefix,'|'),mac.Sum(nil)...))
 store:=sessions.NewCookieStore(newKey,nil,oldKey,nil);store.MaxAge(600)
 request:=httptest.NewRequest("GET","https://example.test/",nil)
 request.Header.Set("Cookie","sid="+fixture)
 session,err:=store.Get(request,"sid");if err != nil || session.IsNew || session.Values["count"] !=7 {t.Fatalf("load: %v %#v",err,session)}
 again,err:=store.Get(request,"sid");if err!=nil || again!=session {t.Fatal("request registry identity")}
 recorder:=httptest.NewRecorder();if err:=session.Save(request,recorder);err!=nil {t.Fatal(err)}
 cookies:=recorder.Result().Cookies();if len(cookies)!=1 || cookies[0].MaxAge!=600 {t.Fatalf("cookies %#v",cookies)}
 primary:=securecookie.New(newKey,nil).MaxAge(600);var decoded map[interface{}]interface{}
 if err:=primary.Decode("sid",cookies[0].Value,&decoded);err!=nil || decoded["count"]!=7 {t.Fatalf("primary decode: %v %#v",err,decoded)}
 if timestamp(t,cookies[0].Value)<=issued+60 {t.Fatal("baseline normal Save should use current issuance")}
 if err:=old.Decode("sid",cookies[0].Value,&decoded);err==nil {t.Fatal("old key accepted primary signature")}
 if err:=primary.Decode("other",cookies[0].Value,&decoded);err==nil {t.Fatal("cookie name not authenticated")}
 fmt.Println("SESSION_BASELINE value=7 registry_same=true cookies=1 max_age=600 resave_renews=true primary_only=true")
}
