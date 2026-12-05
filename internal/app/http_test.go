package app

import (
	"bytes"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"fencing-camp/internal/bracket"
)

func newTestServer(t *testing.T) http.Handler {
	t.Helper()
	svc := New()
	if _, err := svc.Create("http-demo", demoPlayers(13)); err != nil {
		t.Fatal(err)
	}
	return NewServer(svc, "../../web/static").Handler()
}

func doJSON(t *testing.T, h http.Handler, method, path string, body any) (int, map[string]any) {
	t.Helper()
	var reader *bytes.Reader
	if body != nil {
		raw, _ := json.Marshal(body)
		reader = bytes.NewReader(raw)
	} else {
		reader = bytes.NewReader(nil)
	}
	req := httptest.NewRequest(method, path, reader)
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	out := map[string]any{}
	if rec.Body.Len() > 0 {
		if err := json.Unmarshal(rec.Body.Bytes(), &out); err != nil {
			t.Fatalf("响应不是 JSON: %v, body=%s", err, rec.Body.String())
		}
	}
	return rec.Code, out
}

func TestHTTPCreateAndGet(t *testing.T) {
	h := newTestServer(t)
	status, body := doJSON(t, h, http.MethodGet, "/api/brackets/http-demo", nil)
	if status != http.StatusOK {
		t.Fatalf("GET 状态码 = %d", status)
	}
	if size, _ := body["size"].(float64); size != 16 {
		t.Errorf("签表容量应为 16，得到 %v", body["size"])
	}
	rounds, _ := body["rounds"].([]any)
	if len(rounds) != 4 {
		t.Errorf("应有 4 轮，得到 %d", len(rounds))
	}
}

func TestHTTPRejectsBadCreate(t *testing.T) {
	h := newTestServer(t)
	status, body := doJSON(t, h, http.MethodPost, "/api/brackets",
		map[string]any{"id": "bad", "players": demoPlayers(5)})
	if status != http.StatusBadRequest {
		t.Fatalf("5 人签表应 400，得到 %d", status)
	}
	if _, ok := body["error"]; !ok {
		t.Error("错误响应应包含 error 字段")
	}
}

func TestHTTPPreviewSubmitRevertCycle(t *testing.T) {
	h := newTestServer(t)
	// 先建立确认链 r1m1 → r2m0。
	entries := []bracket.Entry{
		{Round: 1, Index: 1, ScoreA: 13, ScoreB: 15},
		{Round: 1, Index: 2, ScoreA: 15, ScoreB: 12},
		{Round: 1, Index: 3, ScoreA: 15, ScoreB: 11},
		{Round: 1, Index: 5, ScoreA: 15, ScoreB: 9},
		{Round: 1, Index: 7, ScoreA: 11, ScoreB: 15},
		{Round: 2, Index: 0, ScoreA: 15, ScoreB: 10},
		{Round: 2, Index: 1, ScoreA: 14, ScoreB: 15},
		{Round: 2, Index: 2, ScoreA: 15, ScoreB: 9},
		{Round: 2, Index: 3, ScoreA: 10, ScoreB: 15},
		{Round: 3, Index: 0, ScoreA: 15, ScoreB: 12},
		{Round: 3, Index: 1, ScoreA: 15, ScoreB: 13},
	}
	for _, e := range entries {
		if status, _ := doJSON(t, h, http.MethodPost, "/api/brackets/http-demo/entries", e); status != http.StatusOK {
			t.Fatalf("链路录入 %+v 失败状态码 %d", e, status)
		}
	}

	// 预览改判：200 但 allowed=false，附阻塞清单。
	correction := bracket.Entry{Round: 1, Index: 1, ScoreA: 15, ScoreB: 13}
	status, body := doJSON(t, h, http.MethodPost, "/api/brackets/http-demo/preview", correction)
	if status != http.StatusOK {
		t.Fatalf("预览应返回 200，得到 %d", status)
	}
	if allowed, _ := body["allowed"].(bool); allowed {
		t.Fatal("改判预览应被阻塞")
	}
	blocked, _ := body["blocked"].([]any)
	if len(blocked) != 2 {
		t.Fatalf("阻塞清单应有 2 场，得到 %d", len(blocked))
	}

	// 直接提交：409 + code=blocked。
	status, body = doJSON(t, h, http.MethodPost, "/api/brackets/http-demo/entries", correction)
	if status != http.StatusConflict || body["code"] != "blocked" {
		t.Fatalf("提交应 409 blocked，得到 %d %v", status, body["code"])
	}

	// 逐场撤销后提交成功。
	for _, target := range []struct{ r, i int }{{3, 0}, {2, 0}} {
		status, _ = doJSON(t, h, http.MethodPost, "/api/brackets/http-demo/revert",
			map[string]any{"round": target.r, "index": target.i})
		if status != http.StatusOK {
			t.Fatalf("撤销 r%dm%d 失败，状态码 %d", target.r, target.i, status)
		}
	}
	status, _ = doJSON(t, h, http.MethodPost, "/api/brackets/http-demo/entries", correction)
	if status != http.StatusOK {
		t.Fatalf("依赖松开后改判应 200，得到 %d", status)
	}
}

func TestHTTPWalkoverAndDoubleEmpty(t *testing.T) {
	h := newTestServer(t)
	// 双空位白盒场景无法经正常建表触发，这里验证弃权录入与未知字段拒绝。
	walk := bracket.Entry{Round: 1, Index: 1, Walkover: true, LoserSeed: 9}
	status, _ := doJSON(t, h, http.MethodPost, "/api/brackets/http-demo/entries", walk)
	if status != http.StatusOK {
		t.Fatalf("弃权录入应成功，状态码 %d", status)
	}
	// 撤回弃权。
	status, _ = doJSON(t, h, http.MethodPost, "/api/brackets/http-demo/revert",
		map[string]any{"round": 1, "index": 1})
	if status != http.StatusOK {
		t.Fatalf("撤销弃权应成功，状态码 %d", status)
	}
	// 未知字段被 DisallowUnknownFields 拒绝。
	req := httptest.NewRequest(http.MethodPost, "/api/brackets/http-demo/preview",
		strings.NewReader(`{"round":1,"index":1,"scoreA":15,"scoreB":10,"hack":1}`))
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusBadRequest {
		t.Errorf("未知字段应 400，得到 %d", rec.Code)
	}
}

func TestHTTPSourcesAndStatic(t *testing.T) {
	h := newTestServer(t)
	status, body := doJSON(t, h, http.MethodGet, "/api/brackets/http-demo/sources?round=1&index=0", nil)
	if status != http.StatusOK {
		t.Fatalf("来源查询应 200，得到 %d", status)
	}
	sources, _ := body["sources"].([]any)
	if len(sources) != 2 {
		t.Fatalf("应有两个来源，得到 %d", len(sources))
	}

	req := httptest.NewRequest(http.MethodGet, "/", nil)
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusOK || !strings.Contains(rec.Body.String(), "签表") {
		t.Errorf("首页静态服务异常，状态码 %d", rec.Code)
	}
}

func TestHTTPNotFoundBracket(t *testing.T) {
	h := newTestServer(t)
	status, _ := doJSON(t, h, http.MethodGet, "/api/brackets/missing", nil)
	if status != http.StatusNotFound {
		t.Errorf("不存在签表应 404，得到 %d", status)
	}
}
