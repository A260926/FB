package main

import (
	"bytes"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
)

func doJSON(t *testing.T, h http.Handler, method, path string, body any) (int, map[string]any) {
	t.Helper()
	var r *http.Request
	if body != nil {
		data, err := json.Marshal(body)
		if err != nil {
			t.Fatal(err)
		}
		r = httptest.NewRequest(method, path, bytes.NewReader(data))
		r.Header.Set("Content-Type", "application/json")
	} else {
		r = httptest.NewRequest(method, path, nil)
	}
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, r)
	out := map[string]any{}
	if rec.Body.Len() > 0 {
		_ = json.Unmarshal(rec.Body.Bytes(), &out)
	}
	return rec.Code, out
}

func TestHTTPEndToEnd(t *testing.T) {
	srv := newServer(t.TempDir())
	h := srv.routes()

	code, health := doJSON(t, h, "GET", "/api/health", nil)
	if code != 200 || health["cards"] != float64(12) {
		t.Fatalf("health 异常 code=%d body=%v", code, health)
	}

	// Create a session from the embedded 12-card graph.
	code, created := doJSON(t, h, "POST", "/api/sessions", map[string]any{
		"candidate": "接口测试学员", "budgetSec": 900,
	})
	if code != 201 {
		t.Fatalf("创建会话失败 code=%d body=%v", code, created)
	}
	view := created["view"].(map[string]any)
	sess := view["session"].(map[string]any)
	sid := sess["id"].(string)
	if cur := view["currentCard"].(map[string]any); cur["id"] != "Q01" {
		t.Fatalf("新会话应从 Q01 开始，实际 %v", cur["id"])
	}

	// Record two comps on Q01.
	code, acted := doJSON(t, h, "POST", "/api/sessions/"+sid+"/action", map[string]any{
		"op": "evidence", "compIds": []string{"C_DOC", "C_SAFE"}, "note": "接口记录",
	})
	if code != 200 {
		t.Fatalf("记录证据失败 code=%d body=%v", code, acted)
	}
	rep := acted["evidenceReport"].(map[string]any)
	if len(rep["addedComps"].([]any)) != 2 {
		t.Fatalf("Q01 应新增两个能力点: %v", rep["addedComps"])
	}

	// Advance Q01 -> Q02 with actual 100s.
	code, acted = doJSON(t, h, "POST", "/api/sessions/"+sid+"/action", map[string]any{
		"op": "advance", "to": "Q02", "actualSec": 100, "liveSec": 0,
	})
	if code != 200 {
		t.Fatalf("前进失败 code=%d body=%v", code, acted)
	}
	view = acted["view"].(map[string]any)
	if cur := view["currentCard"].(map[string]any); cur["id"] != "Q02" {
		t.Fatalf("应到达 Q02，实际 %v", cur["id"])
	}

	// Q02 confirms C_OPS (unique) and C_SAFE (shared with Q01).
	code, acted = doJSON(t, h, "POST", "/api/sessions/"+sid+"/action", map[string]any{
		"op": "evidence", "compIds": []string{"C_OPS", "C_SAFE"}, "note": "Q02 接口记录",
	})
	if code != 200 {
		t.Fatalf("Q02 记录证据失败 code=%d body=%v", code, acted)
	}

	// Backtrack to Q01 with Q02 actual 170s: Q02-unique C_OPS is withdrawn,
	// shared C_SAFE survives via the Q01 source.
	code, acted = doJSON(t, h, "POST", "/api/sessions/"+sid+"/action", map[string]any{
		"op": "back", "cardId": "Q01", "currentActualSec": 170,
	})
	if code != 200 {
		t.Fatalf("退回失败 code=%d body=%v", code, acted)
	}
	bt := acted["backtrackReport"].(map[string]any)
	if wd := bt["withdrawn"].([]any); len(wd) != 2 {
		t.Fatalf("应撤回 Q02 的 2 条证据: %v", bt["withdrawn"])
	}
	if kept := bt["keptSharedComps"].([]any); len(kept) != 1 || kept[0] != "C_SAFE" {
		t.Fatalf("共享 C_SAFE 应保留: %v", bt["keptSharedComps"])
	}
	if removed := bt["removedCompIds"].([]any); len(removed) != 1 || removed[0] != "C_OPS" {
		t.Fatalf("应仅移除放弃路径独有的 C_OPS: %v", removed)
	}

	// Explicit save and reload via GET (simulates continuing after restart:
	// a fresh server instance pointed at the same data dir loads from disk).
	code, saved := doJSON(t, h, "POST", "/api/sessions/"+sid+"/save", nil)
	if code != 200 || saved["ok"] != true {
		t.Fatalf("保存失败 code=%d body=%v", code, saved)
	}
	srv2 := newServer(srv.sessions.Dir + "/..")
	h2 := srv2.routes()
	code, got := doJSON(t, h2, "GET", "/api/sessions/"+sid+"?liveSec=5", nil)
	if code != 200 {
		t.Fatalf("重启后加载会话失败 code=%d body=%v", code, got)
	}
	view = got["view"].(map[string]any)
	if cur := view["currentCard"].(map[string]any); cur["id"] != "Q01" {
		t.Fatalf("保存后应从 Q01 继续，实际 %v", cur["id"])
	}
	cov := view["coverage"].(map[string]any)
	if cov["coveredCount"].(float64) != 2 {
		t.Fatalf("恢复后应覆盖 2 个能力点，实际 %v", cov["coveredCount"])
	}

	// Session list.
	code, listed := doJSON(t, h2, "GET", "/api/sessions", nil)
	if code != 200 || len(listed["sessions"].([]any)) != 1 {
		t.Fatalf("会话列表异常 code=%d body=%v", code, listed)
	}

	// Graph edit: invalid graph rejected.
	code, bad := doJSON(t, h, "PUT", "/api/graph", map[string]any{
		"id": "bad", "root": "Q01",
		"competencies": []map[string]any{{"id": "C1", "name": "x"}},
		"cards": []map[string]any{{
			"id": "Q01", "title": "t", "stem": "s", "estSec": 10, "covers": []string{"C9"},
			"edges": []any{},
		}},
	})
	if code != 400 || bad["ok"] != false {
		t.Fatalf("非法图应返回 400，实际 code=%d body=%v", code, bad)
	}

	// Valid edit persists and is served.
	_, gresp := doJSON(t, h, "GET", "/api/graph", nil)
	graph := gresp["graph"].(map[string]any)
	graph["title"] = "接口编辑后的图"
	code, put := doJSON(t, h, "PUT", "/api/graph", graph)
	if code != 200 || put["ok"] != true {
		t.Fatalf("合法图保存失败 code=%d body=%v", code, put)
	}
	code, g2 := doJSON(t, h, "GET", "/api/graph", nil)
	if g2["graph"].(map[string]any)["title"] != "接口编辑后的图" {
		t.Fatalf("编辑后的图未通过 API 生效")
	}
	// Reset restores the twelve-card demo.
	code, reset := doJSON(t, h, "POST", "/api/graph/reset", nil)
	if code != 200 {
		t.Fatalf("重置图失败 code=%d body=%v", code, reset)
	}
	code, g3 := doJSON(t, h, "GET", "/api/graph", nil)
	if cards := g3["graph"].(map[string]any)["cards"].([]any); len(cards) != 12 {
		t.Fatalf("重置后应恢复 12 卡，实际 %d", len(cards))
	}

	// Static pages are embedded and served.
	for _, p := range []string{"/", "/screen.html", "/replay.html", "/edit.html", "/app.css", "/common.js", "/console.js", "/screen.js", "/replay.js", "/edit.js"} {
		r := httptest.NewRequest("GET", p, nil)
		rec := httptest.NewRecorder()
		h.ServeHTTP(rec, r)
		if rec.Code != 200 {
			t.Fatalf("静态资源 %s 返回 %d", p, rec.Code)
		}
	}
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest("GET", "/", nil))
	if !strings.Contains(rec.Body.String(), "口试追问控制台") {
		t.Fatal("首页应是控制台页面")
	}
}
