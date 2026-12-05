package main

import (
	"bytes"
	"encoding/json"
	"io"
	"net/http"
	"net/http/httptest"
	"path/filepath"
	"strings"
	"testing"

	"volleyballboard/internal/engine"
)

// 沙箱不允许绑定本地端口，因此用 httptest.NewRecorder 直接驱动
// http.ServeMux，路由匹配、处理器与 JSON 编解码全部照常覆盖，只是不经过真实套接字。
func newTestHandler(t *testing.T) (http.Handler, *server) {
	t.Helper()
	store, err := engine.NewStore(filepath.Join(t.TempDir(), "data"))
	if err != nil {
		t.Fatal(err)
	}
	srv := &server{store: store}
	return newMux(srv), srv
}

type apiPayload struct {
	Match   engine.Match       `json:"match"`
	DemoLog []engine.DemoEvent `json:"demoLog"`
	Rules   []string           `json:"rules"`
	Error   string             `json:"error"`
}

func doRequest(t *testing.T, h http.Handler, method, path string, body any) (int, []byte) {
	t.Helper()
	var reader io.Reader
	if body != nil {
		raw, err := json.Marshal(body)
		if err != nil {
			t.Fatal(err)
		}
		reader = bytes.NewReader(raw)
	} else if method == http.MethodPost {
		reader = strings.NewReader("null")
	}
	req := httptest.NewRequest(method, path, reader)
	req.Header.Set("Content-Type", "application/json")
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	return rec.Code, rec.Body.Bytes()
}

func apiCall(t *testing.T, h http.Handler, method, path string, body any) (int, apiPayload) {
	t.Helper()
	status, raw := doRequest(t, h, method, path, body)
	var p apiPayload
	_ = json.Unmarshal(raw, &p)
	return status, p
}

func TestStaticPagesServed(t *testing.T) {
	h, _ := newTestHandler(t)
	for _, path := range []string{"/", "/view", "/static/app.js", "/static/board.js", "/static/view.js", "/static/styles.css"} {
		status, raw := doRequest(t, h, http.MethodGet, path, nil)
		if status != http.StatusOK || len(raw) == 0 {
			t.Errorf("GET %s 状态码 = %d，长度 = %d", path, status, len(raw))
		}
	}
	// 未知路径 404。
	status, _ := doRequest(t, h, http.MethodGet, "/nope", nil)
	if status != http.StatusNotFound {
		t.Errorf("未知路径应 404，got %d", status)
	}
}

func TestRulesEndpoint(t *testing.T) {
	h, _ := newTestHandler(t)
	status, p := apiCall(t, h, http.MethodGet, "/api/rules", nil)
	if status != http.StatusOK || len(p.Rules) != len(rules) {
		t.Fatalf("规则接口异常: status=%d rules=%d", status, len(p.Rules))
	}
}

// 端到端：自由人拦截、替换链保护、搭档限制、撤销联动与保存回放。
func TestAPIFullWorkflow(t *testing.T) {
	h, _ := newTestHandler(t)

	// 没有打开的板时取状态应 404。
	if status, _ := apiCall(t, h, http.MethodGet, "/api/state", nil); status != http.StatusNotFound {
		t.Fatalf("空状态应 404，got %d", status)
	}

	// 新建板。
	status, p := apiCall(t, h, http.MethodPost, "/api/new", map[string]any{
		"id":       "it-board",
		"liberoId": "l",
		"rotation": []string{"p1", "p2", "p3", "p4", "p5", "p6"},
		"server":   "home",
	})
	if status != http.StatusOK {
		t.Fatalf("新建板失败: %d %s", status, p.Error)
	}

	// 自由人上前排被拒（409）。
	if status, p := apiCall(t, h, http.MethodPost, "/api/libero", map[string]any{"position": 3}); status != http.StatusConflict ||
		!strings.Contains(p.Error, "后排") {
		t.Fatalf("自由人前排应 409，got %d %s", status, p.Error)
	}
	// 自由人在6号位（索引5）上场成功。
	if status, p := apiCall(t, h, http.MethodPost, "/api/libero", map[string]any{"position": 5}); status != http.StatusOK {
		t.Fatalf("自由人后排替换应成功，got %d %s", status, p.Error)
	}
	// 自由人在场时夺权得分被拦截（下一轮转到发球位）。
	if status, p := apiCall(t, h, http.MethodPost, "/api/score", map[string]any{"winner": "away"}); status != http.StatusConflict ||
		!strings.Contains(p.Error, "发球") {
		t.Fatalf("自由人发球轮转应 409，got %d %s", status, p.Error)
	}
	// 普通换人不能洗掉自由人替换链。
	if status, p := apiCall(t, h, http.MethodPost, "/api/sub", map[string]any{
		"pairKey": "B", "benchId": "b2", "position": 5,
	}); status != http.StatusConflict || !strings.Contains(p.Error, "替换链") {
		t.Fatalf("替换链清洗应 409，got %d %s", status, p.Error)
	}
	// 自由人原位换回，客队得分放行并轮转。
	if status, _ := apiCall(t, h, http.MethodPost, "/api/libero", map[string]any{"position": 5}); status != http.StatusOK {
		t.Fatal("自由人换回应成功")
	}
	status, p = apiCall(t, h, http.MethodPost, "/api/score", map[string]any{"winner": "away"})
	if status != http.StatusOK {
		t.Fatalf("客队得分应成功，got %d %s", status, p.Error)
	}
	if p.Match.Server != engine.Away || p.Match.RotCount != 1 {
		t.Fatalf("夺权后应客队发球且轮转一次: server=%s rot=%d", p.Match.Server, p.Match.RotCount)
	}
	if p.Match.Rotation[0] != "p6" {
		t.Fatalf("顺时针轮转结果异常: %v", p.Match.Rotation)
	}

	// 普通换人组合 A 在4号位（轮转后 p4 位于索引4）登记 b1↔p4。
	status, p = apiCall(t, h, http.MethodPost, "/api/sub", map[string]any{
		"pairKey": "A", "benchId": "b1", "position": 4,
	})
	if status != http.StatusOK {
		t.Fatalf("普通换人应成功，got %d %s", status, p.Error)
	}
	// 同一组合改用 b2 → 原搭档限制 409。
	if status, p := apiCall(t, h, http.MethodPost, "/api/sub", map[string]any{
		"pairKey": "A", "benchId": "b2", "position": 4,
	}); status != http.StatusConflict || !strings.Contains(p.Error, "搭档") {
		t.Fatalf("非原搭档应 409，got %d %s", status, p.Error)
	}

	// 接发站位拖动：轮转序号不变。
	rotBefore := append([]string(nil), p.Match.Rotation...)
	status, p = apiCall(t, h, http.MethodPost, "/api/placement", map[string]any{"fromSlot": "s0", "toSlot": "s2"})
	if status != http.StatusOK {
		t.Fatalf("站位拖动应成功，got %d %s", status, p.Error)
	}
	for i := range rotBefore {
		if p.Match.Rotation[i] != rotBefore[i] {
			t.Fatal("拖动站位改变了轮转序号")
		}
	}
	if p.Match.Placement["s0"] != "p2" || p.Match.Placement["s2"] != "p6" {
		t.Fatalf("接发站位互换异常: %+v", p.Match.Placement)
	}

	// 撤销上一次得分（客队那一分）：发球方与轮转一起恢复。
	status, p = apiCall(t, h, http.MethodPost, "/api/undo", nil)
	if status != http.StatusOK {
		t.Fatalf("撤响应成功，got %d %s", status, p.Error)
	}
	if p.Match.Server != engine.Home || p.Match.RotCount != 0 {
		t.Fatalf("撤销后应恢复主队发球、轮转归零: server=%s rot=%d", p.Match.Server, p.Match.RotCount)
	}
	if p.Match.Rotation[0] != "p1" {
		t.Fatalf("撤销后轮转未恢复: %v", p.Match.Rotation)
	}

	// 保存并通过只读接口取回，按回合查看队形。
	if status, p := apiCall(t, h, http.MethodPost, "/api/save", nil); status != http.StatusOK {
		t.Fatalf("保存失败: %d %s", status, p.Error)
	}
	_, rawList := doRequest(t, h, http.MethodGet, "/api/boards", nil)
	var listBody struct {
		Boards []string `json:"boards"`
	}
	if err := json.Unmarshal(rawList, &listBody); err != nil || len(listBody.Boards) != 1 {
		t.Fatalf("保存后应列出 1 块板: %s", rawList)
	}
	status, got := apiCall(t, h, http.MethodGet, "/api/board?id=it-board", nil)
	if status != http.StatusOK || len(got.Match.Turns) == 0 {
		t.Fatalf("只读取回失败: status=%d turns=%d", status, len(got.Match.Turns))
	}
	first := got.Match.Turns[0]
	if first.No != 0 || first.Rotation[0] != "p1" {
		t.Fatalf("第 0 回合回放异常: %+v", first)
	}

	// 结束本局：归档且本局换人资格清空。
	status, p = apiCall(t, h, http.MethodPost, "/api/endset", nil)
	if status != http.StatusOK {
		t.Fatalf("结束本局失败: %d %s", status, p.Error)
	}
	if len(p.Match.Sets) != 1 || len(p.Match.Pairings) != 0 || len(p.Match.Subs) != 0 {
		t.Fatalf("归档/资格清空异常: sets=%d pairings=%d subs=%d",
			len(p.Match.Sets), len(p.Match.Pairings), len(p.Match.Subs))
	}
	if len(p.Match.Sets[0].Turns) == 0 {
		t.Fatal("上一局回放不应为空")
	}
}

// 示例训练过程通过 API 载入时，拦截记录与归档局回放都在。
func TestAPIDemoScenario(t *testing.T) {
	h, _ := newTestHandler(t)
	status, p := apiCall(t, h, http.MethodPost, "/api/demo", nil)
	if status != http.StatusOK {
		t.Fatalf("示例载入失败: %d %s", status, p.Error)
	}
	blocked := 0
	for _, e := range p.DemoLog {
		if !e.OK {
			blocked++
		}
	}
	if blocked < 3 {
		t.Fatalf("示例应含至少 3 次拦截，实际 %d", blocked)
	}
	if len(p.Match.Sets) != 1 || len(p.Match.Sets[0].Turns) != 7 {
		t.Fatalf("示例归档局应含 7 个回合: %+v", p.Match.Sets)
	}
}

// 非法 JSON 返回 400 而不是 500。
func TestAPIBadRequest(t *testing.T) {
	h, _ := newTestHandler(t)
	req := httptest.NewRequest(http.MethodPost, "/api/score", strings.NewReader("{not-json"))
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusBadRequest {
		t.Fatalf("非法 JSON 应 400，got %d", rec.Code)
	}
}
