package server

import (
	"bytes"
	"context"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"strconv"
	"strings"
	"sync"
	"testing"
	"time"

	"radiodrill/internal/radio"
)

func newTestHandler(t *testing.T) (*Server, http.Handler) {
	t.Helper()
	return newTestHandlerTail(t, 200)
}

func newTestHandlerTail(t *testing.T, tailMs int64) (*Server, http.Handler) {
	t.Helper()
	srv := New(Config{TailMs: tailMs, Stations: []StationConfig{
		{ID: 1, Name: "一席"}, {ID: 2, Name: "二席"}, {ID: 3, Name: "三席"},
	}})
	return srv, srv.Handler()
}

func do(handler http.Handler, method, path, body string) *httptest.ResponseRecorder {
	var r *http.Request
	if body == "" {
		r = httptest.NewRequest(method, path, nil)
	} else {
		r = httptest.NewRequest(method, path, strings.NewReader(body))
		r.Header.Set("Content-Type", "application/json")
	}
	rec := httptest.NewRecorder()
	handler.ServeHTTP(rec, r)
	return rec
}

func getState(t *testing.T, handler http.Handler) StateMsg {
	t.Helper()
	rec := do(handler, http.MethodGet, "/api/state", "")
	if rec.Code != 200 {
		t.Fatalf("/api/state 状态码 %d", rec.Code)
	}
	var snap StateMsg
	if err := json.Unmarshal(rec.Body.Bytes(), &snap); err != nil {
		t.Fatalf("状态解码失败: %v", err)
	}
	return snap
}

func postOutcome(t *testing.T, handler http.Handler, path, body string) radio.Outcome {
	t.Helper()
	rec := do(handler, http.MethodPost, path, body)
	if rec.Code != 200 {
		t.Fatalf("POST %s 状态码 %d: %s", path, rec.Code, rec.Body.String())
	}
	var o radio.Outcome
	if err := json.Unmarshal(rec.Body.Bytes(), &o); err != nil {
		t.Fatalf("反馈解码失败: %v", err)
	}
	return o
}

func TestStateAndPages(t *testing.T) {
	_, handler := newTestHandler(t)
	snap := getState(t, handler)
	if len(snap.Stations) != 3 || snap.TailMs != 200 || snap.Channel.State != "free" {
		t.Fatalf("初始状态错误: %+v", snap)
	}
	for _, path := range []string{"/", "/station/1/", "/instructor/", "/static/app.js", "/static/styles.css"} {
		rec := do(handler, http.MethodGet, path, "")
		if rec.Code != 200 {
			t.Errorf("页面 %s 状态码 %d", path, rec.Code)
		}
	}
	if rec := do(handler, http.MethodGet, "/nope", ""); rec.Code != 404 {
		t.Errorf("未知路径应 404, 得到 %d", rec.Code)
	}
}

func TestHTTPChannelRules(t *testing.T) {
	_, handler := newTestHandler(t)
	base := "/api/stations"

	if o := postOutcome(t, handler, base+"/1/press", `{"session":1}`); o.Kind != radio.OutGranted {
		t.Fatalf("席位1 应获准, 得到 %s", o.Kind)
	}
	if o := postOutcome(t, handler, base+"/2/press", `{"session":1}`); o.Kind != radio.OutBusyTx {
		t.Fatalf("席位2 应判忙, 得到 %s", o.Kind)
	}
	if o := postOutcome(t, handler, base+"/2/emergency", `{"session":1}`); o.Kind != radio.OutEmergencyGranted {
		t.Fatalf("紧急呼叫应获准, 得到 %s", o.Kind)
	}
	snap := getState(t, handler)
	if snap.Channel.Holder != 2 || !snap.Stations[0].Aborted {
		t.Fatalf("中止后状态错误: %+v", snap.Channel)
	}
}

func TestHTTPDisconnectStaleAndReconnect(t *testing.T) {
	// 尾音设为 0：本用例只验证会话代次，避免与实时尾音窗口耦合。
	_, handler := newTestHandlerTail(t, 0)
	base := "/api/stations"

	postOutcome(t, handler, base+"/1/press", `{"session":1}`)
	postOutcome(t, handler, base+"/1/disconnect", `{}`)
	if snap := getState(t, handler); snap.Channel.Holder != 0 {
		t.Fatalf("断线后应释放频道: %+v", snap.Channel)
	}

	rec := do(handler, http.MethodPost, base+"/1/connect", "")
	var conn struct {
		Session int64 `json:"session"`
	}
	if err := json.Unmarshal(rec.Body.Bytes(), &conn); err != nil || conn.Session <= 1 {
		t.Fatalf("重连应发放新会话, body=%s err=%v", rec.Body.String(), err)
	}
	// 旧会话令牌按下，必须 stale。
	if o := postOutcome(t, handler, base+"/1/press", `{"session":1}`); o.Kind != radio.OutStale {
		t.Fatalf("旧会话事件应 stale, 得到 %s", o.Kind)
	}
	// 新会话令牌有效。
	body := `{"session":` + strconv.FormatInt(conn.Session, 10) + `}`
	if o := postOutcome(t, handler, base+"/1/press", body); o.Kind != radio.OutGranted {
		t.Fatalf("新会话按下应获准, 得到 %s", o.Kind)
	}
}

func TestSpeedControl(t *testing.T) {
	srv, handler := newTestHandler(t)
	if srv.clock.Speed() != 1 {
		t.Fatal("初始倍率应为 1")
	}
	rec := do(handler, http.MethodPost, "/api/clock/speed", `{"speed":4}`)
	if rec.Code != 200 || srv.clock.Speed() != 4 {
		t.Fatalf("倍率切换错误: code=%d speed=%f", rec.Code, srv.clock.Speed())
	}
	if snap := getState(t, handler); snap.Speed != 4 {
		t.Fatalf("状态应携带倍率 4, 得到 %f", snap.Speed)
	}
}

// streamWriter is an in-memory ResponseWriter that also implements Flusher,
// so the SSE handler can be exercised without binding a port.
type streamWriter struct {
	mu     sync.Mutex
	buf    bytes.Buffer
	header http.Header
}

func (w *streamWriter) Header() http.Header {
	if w.header == nil {
		w.header = http.Header{}
	}
	return w.header
}
func (w *streamWriter) Write(p []byte) (int, error) {
	w.mu.Lock()
	defer w.mu.Unlock()
	return w.buf.Write(p)
}
func (w *streamWriter) WriteHeader(int) {}
func (w *streamWriter) Flush()          {}
func (w *streamWriter) String() string {
	w.mu.Lock()
	defer w.mu.Unlock()
	return w.buf.String()
}

func TestSSEPushesState(t *testing.T) {
	srv, handler := newTestHandler(t)
	srv.StartTicker(50 * time.Millisecond)

	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	req := httptest.NewRequest(http.MethodGet, "/api/events", nil).WithContext(ctx)
	sw := &streamWriter{}
	done := make(chan struct{})
	go func() {
		handler.ServeHTTP(sw, req)
		close(done)
	}()

	// 首帧：连接即推送一次快照。
	deadline := time.Now().Add(2 * time.Second)
	for time.Now().Before(deadline) && !strings.Contains(sw.String(), `"channel"`) {
		time.Sleep(5 * time.Millisecond)
	}
	if !strings.Contains(sw.String(), `"channel"`) {
		t.Fatalf("SSE 首帧缺失: %q", sw.String())
	}

	// 一次按下后应再收到带 holder 的推送帧。
	postOutcome(t, handler, "/api/stations/1/press", `{"session":1}`)
	deadline = time.Now().Add(2 * time.Second)
	for time.Now().Before(deadline) && !strings.Contains(sw.String(), `"holder":1`) {
		time.Sleep(5 * time.Millisecond)
	}
	if !strings.Contains(sw.String(), `"holder":1`) {
		t.Fatalf("SSE 未推送占用状态: %q", sw.String())
	}

	cancel()
	<-done // 处理器必须随上下文结束而退出，不能泄漏 goroutine
}

func TestBatchSameInstantArbitration(t *testing.T) {
	_, handler := newTestHandler(t)
	body := `{"requests":[
		{"kind":"press","station":3,"session":1},
		{"kind":"press","station":1,"session":1},
		{"kind":"press","station":2,"session":1}
	]}`
	rec := do(handler, http.MethodPost, "/api/batch", body)
	if rec.Code != 200 {
		t.Fatalf("batch 状态码 %d: %s", rec.Code, rec.Body.String())
	}
	var parsed struct {
		Outcomes []radio.Outcome `json:"outcomes"`
	}
	if err := json.Unmarshal(rec.Body.Bytes(), &parsed); err != nil {
		t.Fatal(err)
	}
	if len(parsed.Outcomes) != 3 {
		t.Fatalf("应返回 3 条与输入对齐的反馈, 得到 %d", len(parsed.Outcomes))
	}
	want := map[int]string{1: radio.OutGranted, 2: radio.OutBusyTx, 3: radio.OutBusyTx}
	for _, o := range parsed.Outcomes {
		if o.Kind != want[o.Station] {
			t.Errorf("席位 %d 期望 %s, 得到 %s", o.Station, want[o.Station], o.Kind)
		}
	}
}

func TestReset(t *testing.T) {
	_, handler := newTestHandler(t)
	postOutcome(t, handler, "/api/stations/1/press", `{"session":1}`)
	if rec := do(handler, http.MethodPost, "/api/reset", ""); rec.Code != 200 {
		t.Fatalf("重置状态码 %d", rec.Code)
	}
	snap := getState(t, handler)
	if snap.Channel.State != "free" || len(snap.Calls) != 0 {
		t.Fatalf("重置未清空频道: %+v", snap.Channel)
	}
	if snap.Stations[0].Session != 2 {
		t.Fatalf("重置应轮换会话号, 得到 %d", snap.Stations[0].Session)
	}
}
