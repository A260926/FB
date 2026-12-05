package web

import (
	"bytes"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"powerlab/internal/powerlab"
)

func do(t *testing.T, h http.Handler, method, path string, body any) *httptest.ResponseRecorder {
	t.Helper()
	var r *http.Request
	if body != nil {
		raw, _ := json.Marshal(body)
		r = httptest.NewRequest(method, path, bytes.NewReader(raw))
		r.Header.Set("Content-Type", "application/json")
	} else {
		r = httptest.NewRequest(method, path, nil)
	}
	w := httptest.NewRecorder()
	h.ServeHTTP(w, r)
	return w
}

func decode[T any](t *testing.T, w *httptest.ResponseRecorder) T {
	t.Helper()
	var v T
	if err := json.Unmarshal(w.Body.Bytes(), &v); err != nil {
		t.Fatalf("响应 JSON 解析失败：%v；body=%s", err, w.Body.String())
	}
	return v
}

func TestStateStartAdvanceFlow(t *testing.T) {
	srv, err := NewServer(powerlab.DefaultConfig())
	if err != nil {
		t.Fatal(err)
	}
	h := srv.Handler()

	w := do(t, h, http.MethodGet, "/api/state", nil)
	if w.Code != http.StatusOK {
		t.Fatalf("GET /api/state 状态码 = %d", w.Code)
	}
	init := decode[powerlab.Snapshot](t, w)
	if len(init.Rails) != 4 || init.Generation != 0 {
		t.Fatalf("初始快照异常：%d 路, 代次 %d", len(init.Rails), init.Generation)
	}

	w = do(t, h, http.MethodPost, "/api/start", struct{}{})
	if w.Code != http.StatusOK {
		t.Fatalf("start 状态码 = %d, body=%s", w.Code, w.Body.String())
	}
	snap := decode[powerlab.Snapshot](t, w)
	if snap.Generation != 1 {
		t.Fatalf("启动后代次 = %d, want 1", snap.Generation)
	}
	states := map[string]string{}
	for _, r := range snap.Rails {
		states[r.ID] = r.State
	}
	if states["rail_12v"] != powerlab.StateRamping || states["rail_1v8"] != powerlab.StateRamping {
		t.Fatalf("无依赖电源轨应立即爬升：%v", states)
	}
	if states["rail_5v"] != powerlab.StateOff || states["rail_3v3"] != powerlab.StateOff {
		t.Fatalf("有依赖电源轨应保持关闭：%v", states)
	}

	w = do(t, h, http.MethodPost, "/api/advance", advanceReq{Ms: 490})
	snap = decode[powerlab.Snapshot](t, w)
	for _, r := range snap.Rails {
		if r.State != powerlab.StateReady {
			t.Fatalf("推进 490ms 后 %s 应就绪，实际 %s", r.ID, r.State)
		}
	}

	// 注入合格带内跌落：5V 撤回、3.3V 逆序关断、独立 1.8V 不变。
	w = do(t, h, http.MethodPost, "/api/glitch", glitchReq{RailID: "rail_5v", DurationMs: 20, Voltage: 4.5})
	snap = decode[powerlab.Snapshot](t, w)
	states = map[string]string{}
	for _, r := range snap.Rails {
		states[r.ID] = r.State
	}
	if states["rail_5v"] != powerlab.StateObserving {
		t.Fatalf("5V 应撤回为观察，实际 %s", states["rail_5v"])
	}
	if states["rail_3v3"] != powerlab.StateOff {
		t.Fatalf("3.3V 应逆序关断，实际 %s", states["rail_3v3"])
	}
	if states["rail_1v8"] != powerlab.StateReady {
		t.Fatalf("独立 1.8V 不应受影响，实际 %s", states["rail_1v8"])
	}
}

func TestCycleScenarioAndIndependentRail(t *testing.T) {
	srv, _ := NewServer(powerlab.DefaultConfig())
	h := srv.Handler()

	w := do(t, h, http.MethodPost, "/api/config", powerlab.CycleConfig())
	if w.Code != http.StatusOK {
		t.Fatalf("应用环配置失败：%d %s", w.Code, w.Body.String())
	}
	snap := decode[powerlab.Snapshot](t, w)
	if !snap.Cycle.HasCycle {
		t.Fatal("应报告依赖环")
	}
	if got := strings.Join(snap.Cycle.Path, "->"); got != "cyc_a->cyc_c->cyc_b->cyc_a" {
		t.Fatalf("环路 = %s", got)
	}

	do(t, h, http.MethodPost, "/api/start", struct{}{})
	w = do(t, h, http.MethodPost, "/api/advance", advanceReq{Ms: 200})
	snap = decode[powerlab.Snapshot](t, w)
	states := map[string]string{}
	for _, r := range snap.Rails {
		states[r.ID] = r.State
	}
	for _, id := range []string{"cyc_a", "cyc_b", "cyc_c"} {
		if states[id] != powerlab.StateBlocked {
			t.Fatalf("%s 应阻塞，实际 %s", id, states[id])
		}
	}
	if states["rail_iso"] != powerlab.StateReady {
		t.Fatalf("环外独立电源应就绪，实际 %s", states["rail_iso"])
	}
}

func TestInvalidConfigRejected(t *testing.T) {
	srv, _ := NewServer(powerlab.DefaultConfig())
	h := srv.Handler()
	bad := powerlab.Config{StableWindowMs: 100, Rails: []powerlab.RailConfig{{
		ID: "x", TargetVoltage: 5, GoodLow: 6, GoodHigh: 5, // 门限倒置
		Undervoltage: 4, FaultAction: powerlab.ActionRetry,
	}}}
	w := do(t, h, http.MethodPost, "/api/config", bad)
	if w.Code != http.StatusBadRequest {
		t.Fatalf("无效配置应返回 400，实际 %d", w.Code)
	}
	errResp := decode[map[string]string](t, w)
	if errResp["error"] == "" {
		t.Fatal("错误响应应包含 error 说明")
	}
}

func TestStaticIndexServed(t *testing.T) {
	srv, _ := NewServer(powerlab.DefaultConfig())
	w := do(t, srv.Handler(), http.MethodGet, "/", nil)
	if w.Code != http.StatusOK {
		t.Fatalf("首页状态码 = %d", w.Code)
	}
	if !strings.Contains(w.Header().Get("Content-Type"), "text/html") {
		t.Fatalf("首页 Content-Type = %q", w.Header().Get("Content-Type"))
	}
	if !strings.Contains(w.Body.String(), "多路电源上电虚拟控制台") {
		t.Fatal("首页内容异常")
	}
}

func TestScenarioList(t *testing.T) {
	srv, _ := NewServer(powerlab.DefaultConfig())
	w := do(t, srv.Handler(), http.MethodGet, "/api/scenarios", nil)
	if w.Code != http.StatusOK {
		t.Fatalf("scenarios 状态码 = %d", w.Code)
	}
	all := decode[map[string]powerlab.Config](t, w)
	if _, ok := all["default"]; !ok {
		t.Fatal("缺少 default 示例")
	}
	if _, ok := all["cycle"]; !ok {
		t.Fatal("缺少 cycle 示例")
	}
}
