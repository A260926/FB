package main

import (
	"bytes"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
)

// newTestHandler 以仓库静态目录装配完整处理器，不监听任何端口。
func newTestHandler(t *testing.T) http.Handler {
	t.Helper()
	return newHandler("../../web/static")
}

func getJSON(t *testing.T, h http.Handler, path string) (int, map[string]any) {
	t.Helper()
	req := httptest.NewRequest(http.MethodGet, path, nil)
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	out := map[string]any{}
	if rec.Body.Len() > 0 && strings.Contains(rec.Header().Get("Content-Type"), "json") {
		if err := json.Unmarshal(rec.Body.Bytes(), &out); err != nil {
			t.Fatalf("GET %s 响应非 JSON: %v", path, err)
		}
	}
	return rec.Code, out
}

func postJSON(t *testing.T, h http.Handler, path string, body any) (int, map[string]any) {
	t.Helper()
	raw, _ := json.Marshal(body)
	req := httptest.NewRequest(http.MethodPost, path, bytes.NewReader(raw))
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	out := map[string]any{}
	if rec.Body.Len() > 0 {
		_ = json.Unmarshal(rec.Body.Bytes(), &out)
	}
	return rec.Code, out
}

func TestDemoBracketPreloaded(t *testing.T) {
	h := newTestHandler(t)
	status, body := getJSON(t, h, "/api/brackets/demo-13")
	if status != http.StatusOK {
		t.Fatalf("演示签表应预载，状态码 %d", status)
	}
	if size, _ := body["size"].(float64); size != 16 {
		t.Errorf("容量应为 16，得到 %v", body["size"])
	}
	rounds, _ := body["rounds"].([]any)
	first, _ := rounds[0].([]any)
	if len(first) != 8 {
		t.Errorf("首轮应有 8 场，得到 %d", len(first))
	}
}

func TestDemoTranscriptFixedSteps(t *testing.T) {
	h := newTestHandler(t)
	status, body := getJSON(t, h, "/api/demo/transcript")
	if status != http.StatusOK {
		t.Fatalf("演示剧本应 200，得到 %d", status)
	}
	if body["bracketSize"].(float64) != 16 {
		t.Errorf("剧本签表容量应为 16")
	}
	steps, _ := body["steps"].([]any)
	if len(steps) < 8 {
		t.Fatalf("固定步骤过少：%d", len(steps))
	}
	// 终局决赛阵容应为 8 vs 2。
	finalView, _ := body["finalView"].(map[string]any)
	finalRounds, _ := finalView["rounds"].([]any)
	finalRound, _ := finalRounds[3].([]any)
	final, _ := finalRound[0].(map[string]any)
	if final["slotA"].(float64) != 8 || final["slotB"].(float64) != 2 {
		t.Errorf("决赛阵容应为 8 vs 2，得到 %v vs %v", final["slotA"], final["slotB"])
	}
}

func TestFullCorrectionFlowOverHTTP(t *testing.T) {
	h := newTestHandler(t)
	correction := map[string]any{"round": 1, "index": 1, "scoreA": 15, "scoreB": 13}

	// 预览被阻塞。
	status, body := postJSON(t, h, "/api/brackets/demo-13/preview", correction)
	if status != http.StatusOK || body["allowed"].(bool) {
		t.Fatalf("纠错预览应被阻塞，status=%d body=%v", status, body["allowed"])
	}
	if len(body["blocked"].([]any)) != 2 {
		t.Fatalf("应阻塞 2 场，得到 %d", len(body["blocked"].([]any)))
	}
	// 直接提交 409。
	if status, body = postJSON(t, h, "/api/brackets/demo-13/entries", correction); status != http.StatusConflict {
		t.Fatalf("被阻塞提交应 409，得到 %d", status)
	}
	// 逐场撤销。
	for _, target := range []map[string]any{{"round": 3, "index": 0}, {"round": 2, "index": 0}} {
		if status, _ = postJSON(t, h, "/api/brackets/demo-13/revert", target); status != http.StatusOK {
			t.Fatalf("撤销 %v 失败：%d", target, status)
		}
	}
	// 再次预览放行，提交成功。
	if status, body = postJSON(t, h, "/api/brackets/demo-13/preview", correction); status != http.StatusOK || !body["allowed"].(bool) {
		t.Fatalf("撤销后预览应放行，status=%d reason=%v", status, body["reason"])
	}
	if status, body = postJSON(t, h, "/api/brackets/demo-13/entries", correction); status != http.StatusOK {
		t.Fatalf("改判提交应 200，得到 %d", status)
	}
	// 另一半签表半决赛保持原样。
	rounds := body["rounds"].([]any)
	semis, _ := rounds[2].([]any)
	other, _ := semis[1].(map[string]any)
	if other["winner"].(float64) != 2 || other["status"] != "finished" {
		t.Errorf("r3m1 应保持 2 号已确认，得到 %+v", other)
	}
}

func TestResetEndpoint(t *testing.T) {
	h := newTestHandler(t)
	// 先改动签表（撤销一场）。
	postJSON(t, h, "/api/brackets/demo-13/revert", map[string]any{"round": 3, "index": 0})
	status, body := postJSON(t, h, "/api/demo/reset", map[string]any{})
	if status != http.StatusOK {
		t.Fatalf("重置应 200，得到 %d", status)
	}
	rounds, _ := body["rounds"].([]any)
	semis, _ := rounds[2].([]any)
	semi0, _ := semis[0].(map[string]any)
	if semi0["status"] != "finished" {
		t.Errorf("重置后 r3m0 应恢复 finished，得到 %v", semi0["status"])
	}
}

func TestStaticAssetsServed(t *testing.T) {
	h := newTestHandler(t)
	for _, p := range []string{"/", "/static/app.js", "/static/bracket-view.js", "/static/styles.css", "/static/RULES.html"} {
		req := httptest.NewRequest(http.MethodGet, p, nil)
		rec := httptest.NewRecorder()
		h.ServeHTTP(rec, req)
		if rec.Code != http.StatusOK {
			t.Errorf("静态资源 %s 应 200，得到 %d", p, rec.Code)
		}
	}
}
