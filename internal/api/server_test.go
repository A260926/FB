package api

import (
	"bytes"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"testing"

	"firedrill/internal/drill"
	"firedrill/web"
)

func newTestServer(t *testing.T) *Server {
	t.Helper()
	return New(drill.MustNewDefaultStore())
}

func perform(t *testing.T, h http.Handler, method, target string, body any) *httptest.ResponseRecorder {
	t.Helper()
	var buf *bytes.Buffer
	if body != nil {
		raw, err := json.Marshal(body)
		if err != nil {
			t.Fatalf("编码请求体失败：%v", err)
		}
		buf = bytes.NewBuffer(raw)
	} else {
		buf = bytes.NewBuffer(nil)
	}
	req := httptest.NewRequest(method, target, buf)
	if body != nil {
		req.Header.Set("Content-Type", "application/json")
	}
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	return rec
}

func decodeView(t *testing.T, rec *httptest.ResponseRecorder) drill.View {
	t.Helper()
	var v drill.View
	if err := json.Unmarshal(rec.Body.Bytes(), &v); err != nil {
		t.Fatalf("响应不是合法 View JSON：%v\nbody=%s", err, rec.Body.String())
	}
	return v
}

func TestStateEndpoint(t *testing.T) {
	srv := newTestServer(t)
	rec := perform(t, srv.Handler(), http.MethodGet, "/api/state", nil)
	if rec.Code != http.StatusOK {
		t.Fatalf("GET /api/state = %d, body=%s", rec.Code, rec.Body.String())
	}
	v := decodeView(t, rec)
	if v.Scenario.ID != "classroom-loop-dual-exit-v1" {
		t.Fatalf("场景 ID 异常：%s", v.Scenario.ID)
	}
	if len(v.Teams) != 3 || len(v.Scenario.ExitNodes()) != 2 {
		t.Fatalf("应有 3 队与 2 出口：teams=%d exits=%d", len(v.Teams), len(v.Scenario.ExitNodes()))
	}
	if v.Round.Number != 1 {
		t.Fatalf("初始轮次应为 1，实际 %d", v.Round.Number)
	}
}

func TestAPIMoveMarkDoorResetFlow(t *testing.T) {
	srv := newTestServer(t)
	h := srv.Handler()

	// 移动 T1 到 C_W（穿过出口门 DA，铺第一段绳）。
	rec := perform(t, h, http.MethodPost, "/api/move", map[string]string{"teamId": "team-1", "nodeId": "C_W"})
	if rec.Code != http.StatusOK {
		t.Fatalf("移动失败：%d %s", rec.Code, rec.Body.String())
	}
	v := decodeView(t, rec)
	if v.Teams[0].Current != "C_W" || len(v.Teams[0].Rope) != 1 {
		t.Fatalf("T1 位置/绳段错误：%+v", v.Teams[0])
	}

	// 不相邻移动被拒（400 + 规则码）。
	rec = perform(t, h, http.MethodPost, "/api/move", map[string]string{"teamId": "team-1", "nodeId": "R1"})
	if rec.Code != http.StatusBadRequest {
		t.Fatalf("跨节点移动应 400，实际 %d", rec.Code)
	}
	var errResp struct {
		Error drill.RuleError `json:"error"`
	}
	if err := json.Unmarshal(rec.Body.Bytes(), &errResp); err != nil || errResp.Error.Code != "no_edge" {
		t.Fatalf("应返回 no_edge 规则错误：%s", rec.Body.String())
	}

	// 教员关闭 DA 后，T1 试图退回 EX_A 被门规拒绝。
	rec = perform(t, h, http.MethodPost, "/api/door", map[string]any{"edgeId": "DA", "closed": true})
	if rec.Code != http.StatusOK {
		t.Fatalf("关门失败：%d %s", rec.Code, rec.Body.String())
	}
	rec = perform(t, h, http.MethodPost, "/api/move", map[string]string{"teamId": "team-1", "nodeId": "EX_A"})
	if rec.Code != http.StatusBadRequest {
		t.Fatalf("过关闭门应 400，实际 %d", rec.Code)
	}
	if err := json.Unmarshal(rec.Body.Bytes(), &errResp); err != nil || errResp.Error.Code != "door_closed" {
		t.Fatalf("应返回 door_closed：%s", rec.Body.String())
	}

	// T1 不在房间内，标记被拒。
	rec = perform(t, h, http.MethodPost, "/api/mark", map[string]string{"teamId": "team-1", "roomId": "R1"})
	if rec.Code != http.StatusBadRequest {
		t.Fatalf("不在房间标记应 400，实际 %d", rec.Code)
	}

	// 非法 JSON。
	req := httptest.NewRequest(http.MethodPost, "/api/move", bytes.NewBufferString("{not-json"))
	req.Header.Set("Content-Type", "application/json")
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusBadRequest {
		t.Fatalf("非法 JSON 应 400，实际 %d", rec.Code)
	}

	// 错误方法。
	rec = perform(t, h, http.MethodPost, "/api/state", nil)
	if rec.Code != http.StatusMethodNotAllowed {
		t.Fatalf("POST /api/state 应 405，实际 %d", rec.Code)
	}

	// 重置轮次：轮次 +1、标记清空、门全开、队伍回出口。
	rec = perform(t, h, http.MethodPost, "/api/reset", map[string]struct{}{})
	if rec.Code != http.StatusOK {
		t.Fatalf("重置失败：%d %s", rec.Code, rec.Body.String())
	}
	v = decodeView(t, rec)
	if v.Round.Number != 2 || len(v.Marks) != 0 || v.Doors["DA"] {
		t.Fatalf("重置视图错误：round=%d marks=%d DAclosed=%v", v.Round.Number, len(v.Marks), v.Doors["DA"])
	}
	if v.Teams[0].Current != "EX_A" || len(v.Teams[0].Rope) != 0 {
		t.Fatalf("重置后 T1 应在 EX_A 且绳空：%+v", v.Teams[0])
	}
}

func TestUndoMarkEndpointRemovesOnlyTeamSource(t *testing.T) {
	srv := newTestServer(t)
	h := srv.Handler()
	// T1 与 T2 都走到 R4 并标记。
	for _, n := range []string{"C_W", "C_L6", "C_SW", "C_B1", "R4"} {
		if rec := perform(t, h, http.MethodPost, "/api/move", map[string]string{"teamId": "team-1", "nodeId": n}); rec.Code != 200 {
			t.Fatalf("T1 move %s: %s", n, rec.Body.String())
		}
	}
	if rec := perform(t, h, http.MethodPost, "/api/mark", map[string]string{"teamId": "team-1", "roomId": "R4"}); rec.Code != 200 {
		t.Fatalf("T1 mark: %s", rec.Body.String())
	}
	for _, n := range []string{"C_E", "C_SE", "C_B2", "C_B1", "R4"} {
		if rec := perform(t, h, http.MethodPost, "/api/move", map[string]string{"teamId": "team-2", "nodeId": n}); rec.Code != 200 {
			t.Fatalf("T2 move %s: %s", n, rec.Body.String())
		}
	}
	if rec := perform(t, h, http.MethodPost, "/api/mark", map[string]string{"teamId": "team-2", "roomId": "R4"}); rec.Code != 200 {
		t.Fatalf("T2 mark: %s", rec.Body.String())
	}

	rec := perform(t, h, http.MethodPost, "/api/undo-mark", map[string]string{"teamId": "team-1", "roomId": "R4"})
	if rec.Code != 200 {
		t.Fatalf("撤回失败：%s", rec.Body.String())
	}
	v := decodeView(t, rec)
	if len(v.Marks) != 1 || v.Marks[0].TeamID != "team-2" {
		t.Fatalf("撤回 T1 后应只剩 T2 来源：%+v", v.Marks)
	}
}

func TestStaticFrontendServed(t *testing.T) {
	srv := newTestServer(t)
	assets := os.DirFS("../../web")
	srv.RegisterWeb(assets)
	h := srv.Handler()

	rec := perform(t, h, http.MethodGet, "/", nil)
	if rec.Code != http.StatusOK {
		t.Fatalf("GET / = %d", rec.Code)
	}
	body := rec.Body.String()
	if !bytes.Contains([]byte(body), []byte("消防")) || !bytes.Contains([]byte(body), []byte("svg")) && !bytes.Contains([]byte(body), []byte("SVG")) {
		t.Fatalf("首页内容异常，前 200 字：%.200s", body)
	}
	if ct := rec.Header().Get("Content-Type"); !bytes.Contains([]byte(ct), []byte("text/html")) {
		t.Fatalf("首页 Content-Type 应为 text/html，实际 %s", ct)
	}

	rec = perform(t, h, http.MethodGet, "/app.js", nil)
	if rec.Code != http.StatusOK || !bytes.Contains(rec.Body.Bytes(), []byte("runDemo")) {
		t.Fatalf("/app.js 应可访问且包含前端逻辑：code=%d", rec.Code)
	}
	rec = perform(t, h, http.MethodGet, "/styles.css", nil)
	if rec.Code != http.StatusOK {
		t.Fatalf("/styles.css = %d", rec.Code)
	}
	rec = perform(t, h, http.MethodGet, "/no-such-file", nil)
	if rec.Code != http.StatusNotFound {
		t.Fatalf("缺失静态文件应 404，实际 %d", rec.Code)
	}
}

// TestEmbeddedFrontendServed 验证 //go:embed 打包进二进制的前端三件套
// 能通过同一个 Handler 对外提供（不依赖磁盘路径，也不需要绑定端口）。
func TestEmbeddedFrontendServed(t *testing.T) {
	srv := newTestServer(t)
	srv.RegisterWeb(web.Files)
	h := srv.Handler()

	for _, target := range []string{"/", "/app.js", "/styles.css"} {
		rec := perform(t, h, http.MethodGet, target, nil)
		if rec.Code != http.StatusOK {
			t.Fatalf("内嵌资源 %s 返回 %d：%s", target, rec.Code, rec.Body.String())
		}
	}
	rec := perform(t, h, http.MethodGet, "/", nil)
	if !bytes.Contains(rec.Body.Bytes(), []byte("教室搜索演练台")) {
		t.Fatal("内嵌首页应包含应用标题")
	}
	rec = perform(t, h, http.MethodGet, "/app.js", nil)
	if !bytes.Contains(rec.Body.Bytes(), []byte("runDemo")) || !bytes.Contains(rec.Body.Bytes(), []byte("layerRopes")) {
		t.Fatal("内嵌 app.js 应包含演示与 SVG 渲染逻辑")
	}
}
