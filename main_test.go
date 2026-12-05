package main

import (
	"bytes"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"testing"

	"elevator-demo/internal/elevator"
)

func newTestServer(t *testing.T) http.Handler {
	t.Helper()
	return newMux(&server{eng: elevator.New(8)})
}

func doRequest(t *testing.T, h http.Handler, method, target string, body any) *httptest.ResponseRecorder {
	t.Helper()
	var buf bytes.Buffer
	if body != nil {
		enc := json.NewEncoder(&buf)
		if err := enc.Encode(body); err != nil {
			t.Fatal(err)
		}
	}
	req := httptest.NewRequest(method, target, &buf)
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	return rec
}

func TestHealthAndStaticAssets(t *testing.T) {
	h := newTestServer(t)

	rec := doRequest(t, h, "GET", "/api/health", nil)
	if rec.Code != http.StatusOK {
		t.Fatalf("health status=%d body=%s", rec.Code, rec.Body.String())
	}

	for _, path := range []string{"/", "/app.js", "/styles.css", "/replays/reverse_same_floor.json"} {
		rec := doRequest(t, h, "GET", path, nil)
		if rec.Code != http.StatusOK {
			t.Fatalf("GET %s status=%d", path, rec.Code)
		}
	}
	rec = doRequest(t, h, "GET", "/", nil)
	if !bytes.Contains(rec.Body.Bytes(), []byte("电梯群控课程演示")) {
		t.Fatal("首页应包含应用标题")
	}
}

func TestActionLifecycleOverHTTP(t *testing.T) {
	h := newTestServer(t)

	rec := doRequest(t, h, "POST", "/api/action", map[string]any{
		"type": "hall_call", "floor": 4, "dir": "up", "id": "H1",
	})
	if rec.Code != http.StatusOK {
		t.Fatalf("hall_call status=%d body=%s", rec.Code, rec.Body.String())
	}
	var resp struct {
		State *elevator.Engine `json:"state"`
	}
	if err := json.Unmarshal(rec.Body.Bytes(), &resp); err != nil {
		t.Fatal(err)
	}
	if len(resp.State.Requests) != 1 || resp.State.Requests[0].OwnerCar != "A" {
		t.Fatalf("厅呼归属异常: %+v", resp.State.Requests)
	}

	// 非法动作返回 400。
	rec = doRequest(t, h, "POST", "/api/action", map[string]any{"type": "bogus"})
	if rec.Code != http.StatusBadRequest {
		t.Fatalf("非法动作应 400，实际 %d", rec.Code)
	}

	// 脚本端点记录会话命令，可用于保存回放。
	rec = doRequest(t, h, "GET", "/api/script", nil)
	var script struct {
		Actions []elevator.Action `json:"actions"`
	}
	if err := json.Unmarshal(rec.Body.Bytes(), &script); err != nil {
		t.Fatal(err)
	}
	if len(script.Actions) != 1 || script.Actions[0].Type != "hall_call" {
		t.Fatalf("会话脚本记录异常: %+v", script.Actions)
	}
}

func TestReplayRunEndpointRunsScenario(t *testing.T) {
	h := newTestServer(t)
	raw, err := os.ReadFile("web/replays/loaded_fault.json")
	if err != nil {
		t.Fatal(err)
	}
	var doc map[string]any
	if err := json.Unmarshal(raw, &doc); err != nil {
		t.Fatal(err)
	}
	rec := doRequest(t, h, "POST", "/api/replay/run", doc)
	if rec.Code != http.StatusOK {
		t.Fatalf("replay/run status=%d body=%s", rec.Code, rec.Body.String())
	}
	var out struct {
		Checks []elevator.CheckResult `json:"checks"`
		Error  string                 `json:"error"`
	}
	if err := json.Unmarshal(rec.Body.Bytes(), &out); err != nil {
		t.Fatal(err)
	}
	if out.Error != "" {
		t.Fatalf("回放报错: %s", out.Error)
	}
	if len(out.Checks) == 0 {
		t.Fatal("场景应包含检查结果")
	}
	for _, cr := range out.Checks {
		if !cr.Pass {
			t.Errorf("frame=%d %s 失败: %s", cr.FrameIndex, cr.Type, cr.Detail)
		}
	}
}
