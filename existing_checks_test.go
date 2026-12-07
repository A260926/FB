package echo_test

import (
 "bytes"
 "errors"
 "fmt"
 "io"
 "mime/multipart"
 "net/http/httptest"
 "net/url"
 "strings"
 "testing"
 echo "github.com/labstack/echo/v5"
)
var badCode = errors.New("invalid code")
type code int
func (c *code) UnmarshalParam(v string) error { if v=="bad" { *c=99; return badCode }; *c=code(len(v)); return nil }
type flatForm struct {
 Region string `param:"region"`
 Count int `query:"count" form:"count"`
 Tags []string `query:"tags" form:"tags"`
 Code code `query:"code" form:"code"`
 Attachment *multipart.FileHeader `form:"attachment"`
}
func TestExistingQuery(t *testing.T) {
 e:=echo.New(); var got flatForm
 e.GET("/ship/:region",func(c *echo.Context)error { if err:=c.Bind(&got);err!=nil{return err};return c.String(200,"bound") })
 w:=httptest.NewRecorder(); e.ServeHTTP(w,httptest.NewRequest("GET","/ship/west?count=7&tags=a&tags=b&code=abc",nil))
 if w.Code!=200 || got.Region!="west" || got.Count!=7 || len(got.Tags)!=2 || got.Tags[1]!="b" || got.Code!=3 { t.Fatalf("status=%d model=%+v",w.Code,got) }
 fmt.Println("EXISTING_QUERY_ASSERT route=west count=7 values=2 custom=3")
}
func TestExistingForm(t *testing.T) {
 e:=echo.New();var got flatForm
 e.POST("/ship/:region",func(c *echo.Context)error {if err:=c.Bind(&got);err!=nil{return err};return c.String(200,"bound")})
 v:=url.Values{"count":{"8"},"tags":{"x","y"},"code":{"form"}}
 r:=httptest.NewRequest("POST","/ship/east?count=99",strings.NewReader(v.Encode()));r.Header.Set("Content-Type",echo.MIMEApplicationForm)
 w:=httptest.NewRecorder();e.ServeHTTP(w,r)
 if w.Code!=200 || got.Count!=8 || got.Region!="east" || len(got.Tags)!=2 || got.Code!=4 { t.Fatalf("%d %+v",w.Code,got) }
 fmt.Println("EXISTING_FORM_ASSERT count=8 queryIgnored=true")
}
func TestExistingMultipart(t *testing.T) {
 var body bytes.Buffer;mw:=multipart.NewWriter(&body)
 if err:=mw.WriteField("count","4");err!=nil{t.Fatal(err)}
 part,err:=mw.CreateFormFile("attachment","note.txt");if err!=nil{t.Fatal(err)}
 if _,err=io.WriteString(part,"parcel note\n");err!=nil{t.Fatal(err)};if err=mw.Close();err!=nil{t.Fatal(err)}
 e:=echo.New();var got flatForm;var original *multipart.FileHeader
 e.POST("/ship/:region",func(c *echo.Context)error {
  parsed,err:=c.MultipartForm();if err!=nil{return err};defer parsed.RemoveAll();original=parsed.File["attachment"][0]
  if err=c.Bind(&got);err!=nil{return err};return c.String(200,"bound")
 })
 r:=httptest.NewRequest("POST","/ship/north",&body);r.Header.Set("Content-Type",mw.FormDataContentType());w:=httptest.NewRecorder();e.ServeHTTP(w,r)
 if w.Code!=200 || got.Attachment==nil || got.Attachment!=original || got.Attachment.Filename!="note.txt" || got.Count!=4 {t.Fatalf("status=%d model=%+v",w.Code,got)}
 f,err:=got.Attachment.Open();if err!=nil{t.Fatal(err)};defer f.Close();data,err:=io.ReadAll(f);if err!=nil || string(data)!="parcel note\n"{t.Fatalf("data=%q err=%v",data,err)}
 fmt.Println("EXISTING_MULTIPART_ASSERT filename=note.txt bytes=12 sameHeader=true")
}
func TestExistingErrorsAndGap(t *testing.T) {
 e:=echo.New(); var caught error
 e.GET("/error",func(c *echo.Context)error {var v flatForm;caught=c.Bind(&v);return caught})
 w:=httptest.NewRecorder();e.ServeHTTP(w,httptest.NewRequest("GET","/error?code=bad",nil))
 if w.Code!=400 || !errors.Is(caught,badCode){t.Fatalf("status=%d err=%v",w.Code,caught)}
 fmt.Println("EXISTING_ERROR_ASSERT status=400 cause=true")
 type recipient struct {Quantity int `query:"quantity"`}
 var got struct{Recipients []recipient `query:"recipients"`}
 e.GET("/nested",func(c *echo.Context)error {if err:=c.Bind(&got);err!=nil{return err};return c.String(200,"bound")})
 w=httptest.NewRecorder();e.ServeHTTP(w,httptest.NewRequest("GET","/nested?recipients%5B2%5D.quantity=3",nil))
 if w.Code!=200 || len(got.Recipients)!=0 {t.Fatalf("status=%d model=%+v",w.Code,got)}
 fmt.Println("EXISTING_NESTED_GAP_ASSERT recipients=0")
}
