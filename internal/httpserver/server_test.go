package httpserver

import (
	"bytes"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"stagecue/internal/core"
	"stagecue/internal/replay"
)

func doJSON(t *testing.T, h http.Handler, method, path string, body any) *httptest.ResponseRecorder {
	t.Helper()
	var reader *bytes.Reader
	if body != nil {
		b, err := json.Marshal(body)
		if err != nil {
			t.Fatal(err)
		}
		reader = bytes.NewReader(b)
	} else {
		reader = bytes.NewReader(nil)
	}
	req := httptest.NewRequest(method, path, reader)
	req.Header.Set("Content-Type", "application/json")
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	return rec
}

func TestHealthStateAndEmbeddedFrontend(t *testing.T) {
	srv := New()
	h := srv.Handler()

	rec := doJSON(t, h, "GET", "/api/health", nil)
	if rec.Code != http.StatusOK || !strings.Contains(rec.Body.String(), `"ok":true`) {
		t.Fatalf("health 异常: code=%d body=%s", rec.Code, rec.Body.String())
	}

	rec = doJSON(t, h, "GET", "/api/state", nil)
	if rec.Code != http.StatusOK {
		t.Fatalf("state code=%d", rec.Code)
	}
	var st core.State
	if err := json.Unmarshal(rec.Body.Bytes(), &st); err != nil {
		t.Fatalf("state JSON 解析失败: %v", err)
	}
	if len(st.Cards) != 3 || len(st.Props) != 3 || len(st.Zones) != 3 {
		t.Fatalf("种子数据不完整: cards=%d props=%d zones=%d", len(st.Cards), len(st.Props), len(st.Zones))
	}
	if st.Cards[0].Blockers == nil || len(st.Cards[0].Blockers) != 3 {
		t.Fatalf("卡片应带派生 blockers，实际 %+v", st.Cards[0].Blockers)
	}

	rec = doJSON(t, h, "GET", "/", nil)
	if rec.Code != http.StatusOK || !strings.Contains(rec.Body.String(), "舞台排练安全口令台") {
		t.Fatalf("首页异常: code=%d", rec.Code)
	}
	if ct := rec.Header().Get("Content-Type"); !strings.Contains(ct, "text/html") {
		t.Fatalf("首页 Content-Type=%s", ct)
	}

	rec = doJSON(t, h, "GET", "/app.js", nil)
	if rec.Code != http.StatusOK || !strings.Contains(rec.Body.String(), "replayStep") {
		t.Fatalf("app.js 异常: code=%d", rec.Code)
	}
	rec = doJSON(t, h, "GET", "/styles.css", nil)
	if rec.Code != http.StatusOK || !strings.Contains(rec.Body.String(), "big-stop") {
		t.Fatalf("styles.css 异常: code=%d", rec.Code)
	}
}

func TestEventGateFlowOverHTTP(t *testing.T) {
	srv := New()
	h := srv.Handler()

	// 未确认直接发令 → 拒绝。
	rec := doJSON(t, h, "POST", "/api/events", core.Msg{Type: core.MsgCue, Card: "c1"})
	if rec.Code != http.StatusOK {
		t.Fatalf("event code=%d", rec.Code)
	}
	var resp struct {
		Outcome core.Outcome `json:"outcome"`
		State   core.State   `json:"state"`
	}
	if err := json.Unmarshal(rec.Body.Bytes(), &resp); err != nil {
		t.Fatal(err)
	}
	if resp.Outcome.Accepted || resp.Outcome.Code != core.CodeNeedA {
		t.Fatalf("预期 need_partner_a，实际 %+v", resp.Outcome)
	}

	// 三项确认。
	for _, m := range []core.Msg{
		{Type: core.MsgConfirm, Card: "c1", Role: "a", By: "林岚"},
		{Type: core.MsgConfirm, Card: "c1", Role: "b", By: "赵崎"},
		{Type: core.MsgConfirmZone, Card: "c1", By: "场务"},
	} {
		rec = doJSON(t, h, "POST", "/api/events", m)
		var r2 struct {
			Outcome core.Outcome `json:"outcome"`
		}
		if err := json.Unmarshal(rec.Body.Bytes(), &r2); err != nil {
			t.Fatal(err)
		}
		if !r2.Outcome.Accepted {
			t.Fatalf("确认被拒: %s", r2.Outcome.Reason)
		}
	}

	// 发令成功，响应携带最新状态。
	rec = doJSON(t, h, "POST", "/api/events", core.Msg{Type: core.MsgCue, Card: "c1", By: "舞监"})
	if err := json.Unmarshal(rec.Body.Bytes(), &resp); err != nil {
		t.Fatal(err)
	}
	if !resp.Outcome.Accepted || resp.State.FindCard("c1").Round.Status != "cue" {
		t.Fatalf("口令应成功: %+v", resp.Outcome)
	}

	// 停演锁住；再发令被拒。
	rec = doJSON(t, h, "POST", "/api/events", core.Msg{Type: core.MsgStop, By: "任何人"})
	if err := json.Unmarshal(rec.Body.Bytes(), &resp); err != nil {
		t.Fatal(err)
	}
	if !resp.State.Locked {
		t.Fatal("停演后状态应锁定")
	}
	rec = doJSON(t, h, "POST", "/api/events", core.Msg{Type: core.MsgCue, Card: "c1"})
	if err := json.Unmarshal(rec.Body.Bytes(), &resp); err != nil {
		t.Fatal(err)
	}
	if resp.Outcome.Accepted || resp.Outcome.Code != core.CodeLocked {
		t.Fatalf("锁定期口令应 locked，实际 %+v", resp.Outcome)
	}

	// 重置接口恢复种子。
	rec = doJSON(t, h, "POST", "/api/reset", nil)
	if rec.Code != http.StatusOK {
		t.Fatalf("reset code=%d", rec.Code)
	}
	var st core.State
	if err := json.Unmarshal(rec.Body.Bytes(), &st); err != nil {
		t.Fatal(err)
	}
	if st.Locked || st.FindCard("c1").Round.Generation != 1 {
		t.Fatal("重置未恢复初始状态")
	}
}

func TestReplayEndpoints(t *testing.T) {
	srv := New()
	h := srv.Handler()

	rec := doJSON(t, h, "GET", "/api/scenarios", nil)
	if rec.Code != http.StatusOK {
		t.Fatalf("scenarios code=%d", rec.Code)
	}
	var scResp struct {
		Scenarios []replay.ScenarioDTO `json:"scenarios"`
	}
	if err := json.Unmarshal(rec.Body.Bytes(), &scResp); err != nil {
		t.Fatal(err)
	}
	if len(scResp.Scenarios) != 3 {
		t.Fatalf("主题数=%d", len(scResp.Scenarios))
	}

	rec = doJSON(t, h, "POST", "/api/replay/run", map[string]string{"scriptId": "race-stop-first"})
	if rec.Code != http.StatusOK {
		t.Fatalf("replay run code=%d body=%s", rec.Code, rec.Body.String())
	}
	var report replay.ScriptReport
	if err := json.Unmarshal(rec.Body.Bytes(), &report); err != nil {
		t.Fatal(err)
	}
	if !report.Pass || len(report.Checks) == 0 {
		t.Fatalf("race-stop-first 应全部通过: pass=%v checks=%d", report.Pass, len(report.Checks))
	}

	rec = doJSON(t, h, "POST", "/api/replay/prefix", map[string]any{"scriptId": "handoff-sword-c1-to-c3", "upTo": 4})
	if rec.Code != http.StatusOK {
		t.Fatalf("prefix code=%d", rec.Code)
	}
	var prefix struct {
		Steps []replay.Step `json:"steps"`
		State core.State    `json:"state"`
	}
	if err := json.Unmarshal(rec.Body.Bytes(), &prefix); err != nil {
		t.Fatal(err)
	}
	if len(prefix.Steps) != 4 {
		t.Fatalf("prefix steps=%d", len(prefix.Steps))
	}
	if !prefix.Steps[3].Outcome.Accepted {
		t.Fatal("第 4 步 c1 口令应接受")
	}

	rec = doJSON(t, h, "POST", "/api/replay/run-all", nil)
	if rec.Code != http.StatusOK {
		t.Fatalf("run-all code=%d", rec.Code)
	}
	var all struct {
		Reports []*replay.ScenarioReport `json:"reports"`
	}
	if err := json.Unmarshal(rec.Body.Bytes(), &all); err != nil {
		t.Fatal(err)
	}
	if len(all.Reports) != 3 || !all.Reports[0].Pass {
		t.Fatal("run-all 报告异常")
	}

	// 未知脚本 404。
	rec = doJSON(t, h, "POST", "/api/replay/run", map[string]string{"scriptId": "nope"})
	if rec.Code != http.StatusNotFound {
		t.Fatalf("未知脚本应 404，实际 %d", rec.Code)
	}
}

func TestBadEventBody(t *testing.T) {
	srv := New()
	req := httptest.NewRequest("POST", "/api/events", strings.NewReader(`{not-json`))
	rec := httptest.NewRecorder()
	srv.Handler().ServeHTTP(rec, req)
	if rec.Code != http.StatusBadRequest {
		t.Fatalf("坏 JSON 应 400，实际 %d", rec.Code)
	}

	req = httptest.NewRequest("POST", "/api/events", strings.NewReader(`{"type":""}`))
	rec = httptest.NewRecorder()
	srv.Handler().ServeHTTP(rec, req)
	if rec.Code != http.StatusBadRequest {
		t.Fatalf("缺 type 应 400，实际 %d", rec.Code)
	}

	// 客户端携带额外字段时宽容忽略，消息仍正常处理。
	req = httptest.NewRequest("POST", "/api/events", strings.NewReader(`{"type":"stop","extraField":"x","timestamp":123}`))
	rec = httptest.NewRecorder()
	srv.Handler().ServeHTTP(rec, req)
	if rec.Code != http.StatusOK || !strings.Contains(rec.Body.String(), `"accepted":true`) {
		t.Fatalf("额外字段应被忽略且停演接受: code=%d body=%s", rec.Code, rec.Body.String())
	}
}
