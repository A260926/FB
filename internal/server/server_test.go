package server_test

import (
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"drone-rehearsal/internal/server"
	"drone-rehearsal/internal/sim"
)

func newTestServer(t *testing.T) (*server.Server, *sim.Engine) {
	t.Helper()
	eng := sim.NewEngine(sim.DefaultConfig())
	root := filepath.Join("..", "..")
	scns, err := sim.LoadScenariosFS(os.DirFS(root), "scenarios")
	if err != nil {
		t.Fatalf("加载剧本: %v", err)
	}
	webFS := os.DirFS(filepath.Join(root, "web"))
	return server.New(eng, scns, webFS), eng
}

func doJSON(t *testing.T, h http.Handler, method, target, body string) *httptest.ResponseRecorder {
	t.Helper()
	var r *http.Request
	if body != "" {
		r = httptest.NewRequest(method, target, strings.NewReader(body))
		r.Header.Set("Content-Type", "application/json")
	} else {
		r = httptest.NewRequest(method, target, nil)
	}
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, r)
	return rec
}

func TestHealthAndStaticPages(t *testing.T) {
	srv, _ := newTestServer(t)
	rec := doJSON(t, srv.Handler(), "GET", "/api/health", "")
	if rec.Code != http.StatusOK || !strings.Contains(rec.Body.String(), `"ok": true`) {
		t.Fatalf("health: code=%d body=%s", rec.Code, rec.Body.String())
	}
	for _, page := range []string{"/instructor.html", "/student.html", "/replay.html", "/assets/app.css", "/assets/map.js"} {
		rec := doJSON(t, srv.Handler(), "GET", page, "")
		if rec.Code != http.StatusOK {
			t.Fatalf("静态资源 %s: code=%d", page, rec.Code)
		}
	}
	// 根路径返回门户页。
	rec = doJSON(t, srv.Handler(), "GET", "/", "")
	if rec.Code != http.StatusOK || !strings.Contains(rec.Body.String(), "无人机课程") || !strings.Contains(rec.Body.String(), "instructor.html") {
		t.Fatalf("根页面异常 code=%d", rec.Code)
	}
}

func TestScenariosList(t *testing.T) {
	srv, _ := newTestServer(t)
	rec := doJSON(t, srv.Handler(), "GET", "/api/scenarios", "")
	if rec.Code != 200 {
		t.Fatalf("scenarios code=%d", rec.Code)
	}
	var resp struct {
		Scenarios []sim.ScenarioSummary `json:"scenarios"`
	}
	if err := json.Unmarshal(rec.Body.Bytes(), &resp); err != nil {
		t.Fatal(err)
	}
	if len(resp.Scenarios) < 3 {
		t.Fatalf("剧本数量=%d", len(resp.Scenarios))
	}
}

func TestCommandFlowAndReplayReasons(t *testing.T) {
	srv, eng := newTestServer(t)

	// 配置并开钟。
	body := `{"cmd":"configure","start":true,"config":{
		"home":{"x":0,"y":0},
		"fence":{"x0":-55,"y0":-40,"x1":-35,"y1":40,"top":60},
		"cruiseAlt":40,"battery":100,"lowBattery":20,"drainPerSec":0.05,
		"startPose":{"x":-90,"y":0,"alt":20},"startMode":"alt-hold",
		"returnSpeed":8,"climbRate":3,"descendRate":2.5,"fenceClearance":1,
		"maxAlt":120,"bounds":{"xMin":-200,"yMin":-120,"xMax":200,"yMax":120}}}`
	rec := doJSON(t, srv.Handler(), "POST", "/api/command", body)
	if rec.Code != 200 {
		t.Fatalf("configure: code=%d body=%s", rec.Code, rec.Body.String())
	}

	// 注入失联并推进逻辑时间到围栏等待。
	rec = doJSON(t, srv.Handler(), "POST", "/api/command", `{"cmd":"link_lost"}`)
	if rec.Code != 200 {
		t.Fatalf("link_lost: %d %s", rec.Code, rec.Body.String())
	}
	for i := 0; i < 130; i++ {
		eng.Step(0.1)
	}
	st := eng.Snapshot()
	if st.Phase != sim.PhaseWaitFence {
		t.Fatalf("应进入围栏等待，got %s t=%.1f", st.Phase, st.T)
	}

	// 回放数据必须包含带原因的事件与帧。
	rec = doJSON(t, srv.Handler(), "GET", "/api/replay", "")
	if rec.Code != 200 {
		t.Fatalf("replay code=%d", rec.Code)
	}
	var rp sim.ReplayData
	if err := json.Unmarshal(rec.Body.Bytes(), &rp); err != nil {
		t.Fatal(err)
	}
	if len(rp.Events) < 5 || len(rp.Frames) < 5 {
		t.Fatalf("回放数据过少 events=%d frames=%d", len(rp.Events), len(rp.Frames))
	}
	var waitReason bool
	for _, ev := range rp.Events {
		if ev.Reason == "" {
			t.Fatalf("事件 %d 缺少原因", ev.Seq)
		}
		if ev.PhaseTo == sim.PhaseWaitFence && strings.Contains(ev.Reason, "禁止穿越") {
			waitReason = true
		}
	}
	if !waitReason {
		t.Fatal("回放中应能看到围栏等待的原因事件")
	}

	// 非法指令返回 409/400 且不崩溃。
	rec = doJSON(t, srv.Handler(), "POST", "/api/command", `{"cmd":"set_mode","mode":"bogus"}`)
	if rec.Code < 400 {
		t.Fatalf("非法模式应被拒绝，got %d", rec.Code)
	}
	rec = doJSON(t, srv.Handler(), "POST", "/api/command", `{"cmd":"nope"}`)
	if rec.Code < 400 {
		t.Fatalf("未知指令应被拒绝，got %d", rec.Code)
	}
}

func TestLoadScenarioViaAPI(t *testing.T) {
	srv, eng := newTestServer(t)
	rec := doJSON(t, srv.Handler(), "POST", "/api/command",
		`{"cmd":"load_scenario","scenarioId":"case_return_link_fence"}`)
	if rec.Code != 200 {
		t.Fatalf("load_scenario: %d %s", rec.Code, rec.Body.String())
	}
	st := eng.Snapshot()
	if st.ScriptID != "case_return_link_fence" || st.Status != sim.StatusRunning {
		t.Fatalf("剧本装载异常 script=%q status=%s", st.ScriptID, st.Status)
	}
	rec = doJSON(t, srv.Handler(), "POST", "/api/command",
		`{"cmd":"load_scenario","scenarioId":"does_not_exist"}`)
	if rec.Code != http.StatusNotFound {
		t.Fatalf("未知剧本应 404，got %d", rec.Code)
	}
}
