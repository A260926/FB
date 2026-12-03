package task_support

import (
 "context"
 "fmt"
 "io"
 "net/http/httptest"
 "strings"
 "testing"
 "github.com/jfyne/live"
 "github.com/jfyne/live/page"
)

func TestComponentBaseline(t *testing.T) {
 ctx, cancel := context.WithCancel(context.Background()); defer cancel()
 mounted := 0
 h := live.NewHandler(page.WithComponentMount(func(ctx context.Context, h *live.Handler, s *live.Socket) (*page.Component, error) {
  return page.NewComponent("preview", h, s, page.WithMount(func(ctx context.Context, c *page.Component) error {
   mounted++; c.State = "<Guest>"; return nil
  }), page.WithRender(func(w io.Writer, c *page.Component) error {
   return page.HTML(`<html><head></head><body live-rendered=""><button live-click="{{Event "inc"}}">{{.}}</button></body></html>`, c).Render(w)
  }))
 }), page.WithComponentRenderer())
 engine := live.NewHttpHandler(ctx,h)
 rr := httptest.NewRecorder(); engine.ServeHTTP(rr,httptest.NewRequest("GET","/",nil))
 if rr.Code != 200 || mounted != 1 { t.Fatalf("status=%d mount=%d",rr.Code,mounted) }
 body := rr.Body.String()
 if !strings.Contains(body, "&lt;Guest&gt;") || !strings.Contains(body, "preview--inc") { t.Fatalf("unexpected rendered page: %s",body) }
 if len(rr.Result().Cookies()) == 0 { t.Fatal("missing socket cookie") }
 fmt.Println("BASELINE_COMPONENT_HTTP_OK escaped-name scoped-event mount=1 socket-cookie=present")
}
