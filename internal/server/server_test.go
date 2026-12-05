package server

import (
	"bytes"
	"encoding/json"
	"io"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"testing"

	"argmap/internal/argmap"
)

// 测试通过 ServeHTTP + ResponseRecorder 直接驱动处理器，
// 不绑定真实端口（部分受限环境禁止本地监听）。
func newTestHandler(t *testing.T) http.Handler {
	t.Helper()
	store, err := argmap.NewStore(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	materials, err := os.ReadFile(filepath.Join("..", "..", "materials", "classroom.json"))
	if err != nil {
		t.Fatal(err)
	}
	webDir := os.DirFS(filepath.Join("..", "..", "web"))
	return New(store, materials, webDir)
}

func doJSON(t *testing.T, h http.Handler, method, target string, body any) (int, map[string]any) {
	t.Helper()
	var reader io.Reader
	if body != nil {
		raw, _ := json.Marshal(body)
		reader = bytes.NewReader(raw)
	}
	req := httptest.NewRequest(method, target, reader)
	req.Header.Set("Content-Type", "application/json")
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	out := map[string]any{}
	if rec.Body.Len() > 0 {
		if err := json.Unmarshal(rec.Body.Bytes(), &out); err != nil {
			t.Fatalf("响应不是 JSON: %s", rec.Body.String())
		}
	}
	return rec.Code, out
}

func doRaw(t *testing.T, h http.Handler, method, target string) (int, []byte) {
	t.Helper()
	req := httptest.NewRequest(method, target, nil)
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	return rec.Code, rec.Body.Bytes()
}

func TestAPIWalkthroughAndRoundReplay(t *testing.T) {
	h := newTestHandler(t)

	// 材料接口。
	status, materials := doJSON(t, h, http.MethodGet, "/api/materials", nil)
	if status != http.StatusOK || materials["disclaimer"] == "" {
		t.Fatalf("材料接口异常: %d", status)
	}

	// 用模板一建会话。
	status, created := doJSON(t, h, http.MethodPost, "/api/sessions",
		map[string]string{"templateId": "tpl_burden_withdrawal", "title": "API 演练"})
	if status != http.StatusCreated {
		t.Fatalf("建会话应返回 201，实际 %d", status)
	}
	id, _ := created["id"].(string)
	if id == "" {
		t.Fatalf("响应缺少会话 ID: %v", created)
	}

	// 第 1 轮：裸例外反驳线，不应推翻主张。
	status, snap := doJSON(t, h, http.MethodPost, "/api/sessions/"+id+"/actions",
		map[string]any{"kind": "add_edge",
			"edge": map[string]string{"id": "atk", "type": "attack", "from": "x1", "to": "c"}})
	if status != http.StatusCreated {
		t.Fatalf("动作应返回 201，实际 %d", status)
	}
	cRes := snap["results"].(map[string]any)["c"].(map[string]any)
	if cRes["status"] != "established" {
		t.Fatalf("裸例外不应推翻主张，实际 %v", cRes["status"])
	}

	// 非法动作应返回 4xx 而不是 500。
	status, bad := doJSON(t, h, http.MethodPost, "/api/sessions/"+id+"/actions",
		map[string]any{"kind": "add_edge",
			"edge": map[string]string{"id": "dup", "type": "attack", "from": "x1", "to": "c"}})
	if status != http.StatusBadRequest || bad["error"] == "" {
		t.Fatalf("重复关系线应返回 400 与错误信息，实际 %d %v", status, bad)
	}
	status, _ = doJSON(t, h, http.MethodPost, "/api/sessions/missing/actions",
		map[string]any{"kind": "note"})
	if status != http.StatusNotFound {
		t.Fatalf("未知会话应 404，实际 %d", status)
	}

	// 走完模板一剩余指南动作，最终应有 7 个轮次。
	guide := materials["templates"].([]any)[0].(map[string]any)["guide"].([]any)
	for i, step := range guide {
		if i < 2 { // round 0 是说明，round 1 已手动执行
			continue
		}
		action := step.(map[string]any)["action"].(map[string]any)
		status, _ = doJSON(t, h, http.MethodPost, "/api/sessions/"+id+"/actions", action)
		if status != http.StatusCreated {
			t.Fatalf("第 %d 轮动作失败: %d", i, status)
		}
	}

	// 会话详情包含全部轮次快照。
	status, sess := doJSON(t, h, http.MethodGet, "/api/sessions/"+id, nil)
	if status != http.StatusOK {
		t.Fatalf("会话详情应 200，实际 %d", status)
	}
	rounds := sess["rounds"].([]any)
	if len(rounds) != 7 {
		t.Fatalf("应保存 7 轮，实际 %d", len(rounds))
	}
	// 第 5 轮（撤回共享前提）：r1 未确定而 c 仍成立。
	r5 := rounds[5].(map[string]any)["results"].(map[string]any)
	if r5["r1"].(map[string]any)["status"] != "undetermined" ||
		r5["c"].(map[string]any)["status"] != "established" {
		t.Fatalf("第 5 轮状态传播不符合预期: %v", r5)
	}

	// 单轮回看接口。
	status, one := doJSON(t, h, http.MethodGet, "/api/sessions/"+id+"/rounds/1", nil)
	if status != http.StatusOK || one["round"].(float64) != 1 {
		t.Fatalf("单轮回看异常: %d", status)
	}
	status, _ = doJSON(t, h, http.MethodGet, "/api/sessions/"+id+"/rounds/99", nil)
	if status != http.StatusNotFound {
		t.Fatalf("越界轮次应 404，实际 %d", status)
	}
	status, _ = doJSON(t, h, http.MethodGet, "/api/sessions/"+id+"/rounds/abc", nil)
	if status != http.StatusBadRequest {
		t.Fatalf("非法轮次应 400，实际 %d", status)
	}

	// 列表接口与静态资源。
	status, listRaw := doRaw(t, h, http.MethodGet, "/api/sessions")
	if status != http.StatusOK {
		t.Fatalf("会话列表应 200，实际 %d", status)
	}
	var briefList []map[string]any
	if err := json.Unmarshal(listRaw, &briefList); err != nil || len(briefList) != 1 {
		t.Fatalf("列表应含 1 个会话，实际 %s", listRaw)
	}
	for _, target := range []string{"/", "/app.js", "/styles.css"} {
		status, body := doRaw(t, h, http.MethodGet, target)
		if status != http.StatusOK || len(body) == 0 {
			t.Fatalf("静态资源 %s 应 200 且非空，实际 %d", target, status)
		}
	}
	status, _ = doRaw(t, h, http.MethodGet, "/nope.txt")
	if status != http.StatusNotFound {
		t.Fatalf("未知静态路径应 404，实际 %d", status)
	}
}

func TestAPIRejectsUnknownTemplate(t *testing.T) {
	h := newTestHandler(t)
	status, body := doJSON(t, h, http.MethodPost, "/api/sessions",
		map[string]string{"templateId": "nope"})
	if status != http.StatusNotFound || body["error"] == "" {
		t.Fatalf("未知模板应 404，实际 %d", status)
	}
}
