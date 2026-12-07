package httpclient
import (
 "fmt"
 "io"
 "net/http"
 "net/http/httptest"
 "net/url"
 "testing"
)
func TestBaseline(t *testing.T) {
 seen := make(chan string,8)
 s := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter,r *http.Request){
  switch r.URL.Path {
  case "/login": http.SetCookie(w,&http.Cookie{Name:"sid",Value:"accepted",Path:"/"});http.Redirect(w,r,"/done",http.StatusFound)
  case "/done": c,e:=r.Cookie("sid");if e!=nil||c.Value!="accepted"{t.Errorf("redirect cookie: %v %v",c,e)};_,_=io.WriteString(w,"done")
  case "/inspect": c,e:=r.Cookie("sid");if e==nil{seen<-c.Value}else{seen<-"missing"};_,_=io.WriteString(w,"inspected")
  case "/form": if e:=r.ParseForm();e!=nil{t.Error(e)};if r.Method!="POST"||r.PostForm.Get("name")!="hello world"{t.Errorf("form %s %v",r.Method,r.PostForm)};_,_=io.WriteString(w,"form-ok")
  default: w.WriteHeader(http.StatusNotFound)
  }
 }));defer s.Close()
 c:=NewHttpClient()
 r,e:=c.Get(s.URL+"/login");if e!=nil{t.Fatal(e)};b,e:=r.ToString();r.Body.Close();if e!=nil||b!="done"||r.Request.URL.Path!="/done"{t.Fatalf("redirect %q %v",b,e)}
 r,e=c.Get(s.URL+"/inspect");if e!=nil{t.Fatal(e)};_,e=r.ToString();r.Body.Close();if e!=nil|| <-seen!="accepted"{t.Fatal("shared jar did not retain cookie")};fmt.Println("BASELINE_REDIRECT_COOKIE_SHARED_OK")
 r,e=c.Post(s.URL+"/form",url.Values{"name":{"hello world"}});if e!=nil{t.Fatal(e)};b,e=r.ToString();r.Body.Close();if e!=nil||b!="form-ok"{t.Fatalf("form %q %v",b,e)};fmt.Println("BASELINE_FORM_POST_OK")
 u,_:=url.Parse(s.URL);cookies:=c.Cookies(u.String());if len(cookies)!=1||cookies[0].Name!="sid"||cookies[0].Value!="accepted"{t.Fatalf("cookie query %v",cookies)};fmt.Println("BASELINE_COOKIE_QUERY_OK")
}
