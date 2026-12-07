package retryablehttp

import (
 "bytes"
 "context"
 "errors"
 "io"
 "net/http"
 "reflect"
 "strings"
 "sync/atomic"
 "testing"
 "time"
)

type authorRT func(*http.Request) (*http.Response, error)
func (f authorRT) RoundTrip(r *http.Request) (*http.Response, error) { return f(r) }
type authorBody struct { io.Reader; closed atomic.Int32 }
func (b *authorBody) Close() error { b.closed.Add(1); return nil }
func authorResponse(r *http.Request, code int, body io.ReadCloser) *http.Response {
 return &http.Response{StatusCode: code, Header: make(http.Header), Body: body, Request: r}
}
func authorClient(rt authorRT) *Client {
 c := NewClient(); c.Logger = nil; c.RetryMax = 1
 c.RetryWaitMin = 0; c.RetryWaitMax = 0; c.HTTPClient = &http.Client{Transport: rt}; return c
}

func TestBaselineSequentialReplay(t *testing.T) {
 var sent, made, prepared, backoffs int
 var streams []*authorBody
 var hooks []int
 discarded := &authorBody{Reader: strings.NewReader("discard")}
 final := &authorBody{Reader: strings.NewReader("success-stream")}
 c := authorClient(func(r *http.Request) (*http.Response, error) {
  sent++; data, err := io.ReadAll(r.Body); if err != nil {t.Fatal(err)}
  r.Body.Close(); if string(data) != "payload" {t.Fatalf("payload = %q", data)}
  if sent == 1 {return authorResponse(r, 503, discarded), nil}
  if discarded.closed.Load() != 1 {t.Fatal("old response not closed before retry")}
  return authorResponse(r, 200, final), nil
 })
 c.RequestLogHook = func(_ Logger, _ *http.Request, n int) {hooks = append(hooks, n)}
 c.PrepareRetry = func(r *http.Request) error {prepared++; r.Header.Set("Prepared", "yes"); return nil}
 c.Backoff = func(time.Duration, time.Duration, int, *http.Response) time.Duration {backoffs++; return 0}
 req, err := NewRequest("POST", "http://service.test/call", ReaderFunc(func() (io.Reader, error) {
  made++; b := &authorBody{Reader: bytes.NewReader([]byte("payload"))}; streams = append(streams, b); return b, nil
 })); if err != nil {t.Fatal(err)}
 resp, err := c.Do(req); if err != nil {t.Fatal(err)}
 if sent != 2 || made != 3 || prepared != 1 || backoffs != 1 || !reflect.DeepEqual(hooks, []int{0,1}) {t.Fatalf("sent=%d made=%d prepared=%d backoffs=%d hooks=%v", sent,made,prepared,backoffs,hooks)}
 if streams[0] == streams[1] || streams[1] == streams[2] {t.Fatal("factory did not return independent bodies")}
 for _, b := range streams {if b.closed.Load() != 1 {t.Fatal("request/probe close mismatch")}}
 if final.closed.Load() != 0 {t.Fatal("final stream prematurely closed")}
 data, err := io.ReadAll(resp.Body); if err != nil || string(data) != "success-stream" {t.Fatalf("final=%q err=%v",data,err)}
 resp.Body.Close(); if final.closed.Load() != 1 {t.Fatal("final close mismatch")}
 t.Log("BASELINE_SEQUENTIAL sends=2 factory=3 rounds=2 hooks=[0 1] final_stream=readable")
}

func TestBaselineCancelBackoff(t *testing.T) {
 ctx, cancel := context.WithCancel(context.Background()); defer cancel()
 sent := 0; discarded := &authorBody{Reader: strings.NewReader("retry")}
 c := authorClient(func(r *http.Request) (*http.Response,error) {sent++; return authorResponse(r,503,discarded),nil})
 c.Backoff = func(time.Duration,time.Duration,int,*http.Response) time.Duration {cancel(); return time.Hour}
 req, _ := NewRequestWithContext(ctx,"GET","http://service.test",nil)
 _, err := c.Do(req)
 if !errors.Is(err,context.Canceled) || sent != 1 || discarded.closed.Load() != 1 {t.Fatalf("err=%v sent=%d close=%d",err,sent,discarded.closed.Load())}
 t.Log("BASELINE_CANCEL sends=1 errors.Is=context.Canceled discarded_closed=1")
}

func TestBaselineFactoryFailure(t *testing.T) {
 sentinel := errors.New("factory unavailable"); made, sent := 0,0
 discarded := &authorBody{Reader: strings.NewReader("retry")}
 c := authorClient(func(r *http.Request) (*http.Response,error) {sent++; r.Body.Close(); return authorResponse(r,503,discarded),nil})
 req, err := NewRequest("POST","http://service.test",ReaderFunc(func()(io.Reader,error){made++; if made==3 {return nil,sentinel}; return bytes.NewReader([]byte("request")),nil}))
 if err != nil {t.Fatal(err)}
 _, err = c.Do(req)
 if !errors.Is(err,sentinel) || sent != 1 || made != 3 || discarded.closed.Load() != 1 {t.Fatalf("err=%v sent=%d made=%d closed=%d",err,sent,made,discarded.closed.Load())}
 t.Log("BASELINE_FACTORY_FAILURE sends=1 factory=3 original_error=preserved")
}

func TestBaselineStandardClient(t *testing.T) {
 sent := 0
 c := authorClient(func(r *http.Request)(*http.Response,error){sent++; code:=503; if sent==2 {code=200}; return authorResponse(r,code,io.NopCloser(strings.NewReader("ok"))),nil})
 resp, err := c.StandardClient().Get("http://service.test")
 if err != nil {t.Fatal(err)}; defer resp.Body.Close()
 if sent != 2 || resp.StatusCode != 200 {t.Fatalf("sent=%d status=%d",sent,resp.StatusCode)}
 t.Log("BASELINE_STANDARD_CLIENT sends=2 status=200")
}

func TestBaselineResponseHandler(t *testing.T) {
 sentinel := errors.New("application wants retry"); sent, handled := 0,0
 c := authorClient(func(r *http.Request)(*http.Response,error){sent++; return authorResponse(r,200,io.NopCloser(strings.NewReader("ok"))),nil})
 c.CheckRetry = func(ctx context.Context,resp *http.Response,err error)(bool,error){if errors.Is(err,sentinel){return true,nil}; return DefaultRetryPolicy(ctx,resp,err)}
 req,_ := NewRequest("GET","http://service.test",nil)
 req.SetResponseHandler(func(*http.Response)error{handled++; if handled==1 {return sentinel}; return nil})
 resp,err:=c.Do(req); if err!=nil {t.Fatal(err)}; resp.Body.Close()
 if sent!=2 || handled!=2 {t.Fatalf("sent=%d handled=%d",sent,handled)}
 t.Log("BASELINE_RESPONSE_HANDLER calls=2 policy_can_request_retry=true")
}
