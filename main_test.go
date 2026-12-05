package main

import (
	"bytes"
	"encoding/json"
	"io"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"reflect"
	"strconv"
	"strings"
	"sync"
	"testing"
)

// testEnv 在进程内通过 httptest.ResponseRecorder 调用完整 HTTP 路由
// （mux 方法模式、JSON 编解码、日志/恢复中间件、embed 静态资源都经过），
// 不需要监听真实端口，因此在禁用本地绑定的沙箱中也可运行；
// 真实端口的端到端演示由 scripts/demo-sequence.sh 与 scripts/run.sh 覆盖。
// 每个用例使用独立临时数据目录，消息顺序由测试代码按固定次序发出。
type testEnv struct {
	t       *testing.T
	handler http.Handler
	store   *Store
	dir     string
}

func newTestEnv(t *testing.T) *testEnv {
	t.Helper()
	dir := t.TempDir()
	store, err := OpenStore(dir)
	if err != nil {
		t.Fatalf("OpenStore: %v", err)
	}
	srv, err := NewServer(store)
	if err != nil {
		t.Fatalf("NewServer: %v", err)
	}
	return &testEnv{t: t, handler: srv.Handler(), store: store, dir: dir}
}

func (e *testEnv) serve(method, path string, body any) *httptest.ResponseRecorder {
	e.t.Helper()
	var rdr io.Reader
	if body != nil {
		raw, err := json.Marshal(body)
		if err != nil {
			e.t.Fatalf("marshal body: %v", err)
		}
		rdr = bytes.NewReader(raw)
	}
	req := httptest.NewRequest(method, path, rdr)
	if body != nil {
		req.Header.Set("Content-Type", "application/json")
	}
	rec := httptest.NewRecorder()
	e.handler.ServeHTTP(rec, req)
	return rec
}

func (e *testEnv) request(method, path string, body any) (int, map[string]any) {
	e.t.Helper()
	rec := e.serve(method, path, body)
	var m map[string]any
	if rec.Body.Len() > 0 {
		_ = json.Unmarshal(rec.Body.Bytes(), &m)
	}
	return rec.Code, m
}

func (e *testEnv) state() *State {
	e.t.Helper()
	code, m := e.request(http.MethodGet, "/api/state", nil)
	if code != http.StatusOK {
		e.t.Fatalf("GET /api/state 状态 %d body=%v", code, m)
	}
	raw, _ := json.Marshal(m)
	var st State
	if err := json.Unmarshal(raw, &st); err != nil {
		e.t.Fatalf("decode state: %v", err)
	}
	return &st
}

func (e *testEnv) postState(path string, body any) *State {
	e.t.Helper()
	status, m := e.request(http.MethodPost, path, body)
	if status != http.StatusOK {
		e.t.Fatalf("POST %s 期望 200，实际 %d，响应=%v", path, status, m)
	}
	raw, _ := json.Marshal(m)
	var st State
	if err := json.Unmarshal(raw, &st); err != nil {
		e.t.Fatalf("decode state from response: %v", err)
	}
	return &st
}

func cyclesFrom(t *testing.T, m map[string]any) [][]string {
	t.Helper()
	raw, ok := m["cycles"].([]any)
	if !ok {
		t.Fatalf("响应中缺少 cycles: %v", m)
	}
	out := make([][]string, 0, len(raw))
	for _, c := range raw {
		arr, ok := c.([]any)
		if !ok {
			t.Fatalf("cycle 不是数组: %v", c)
		}
		cs := make([]string, len(arr))
		for i, v := range arr {
			cs[i], _ = v.(string)
		}
		out = append(out, cs)
	}
	return out
}

func floatNear(t *testing.T, got, want float64) {
	t.Helper()
	if got-want > 0.01 || want-got > 0.01 {
		t.Fatalf("频率 %.2f 与期望 %.2f 不符", got, want)
	}
}

func containsCycle(all [][]string, want []string) bool {
	for _, c := range all {
		if reflect.DeepEqual(c, want) {
			return true
		}
	}
	return false
}

// 0. 初始状态与内嵌页面/静态资源。
func TestInitialStateAndStaticAssets(t *testing.T) {
	e := newTestEnv(t)
	st := e.state()
	if st.Revision != InitialRevision {
		t.Fatalf("初始 revision = %d，期望 %d", st.Revision, InitialRevision)
	}
	if len(st.Seats) != 6 {
		t.Fatalf("席位数量 = %d，期望 6", len(st.Seats))
	}
	for _, s := range st.Seats {
		if st.Routes[s.ID] != FloorID {
			t.Fatalf("初始 routes[%s] = %q，期望 floor", s.ID, st.Routes[s.ID])
		}
		if !s.Online {
			t.Fatalf("席位 %s 初始应在线", s.ID)
		}
	}
	if r := st.Resolved["ja"]; r.Audible != FloorID || r.Reason != "route" {
		t.Fatalf("初始 ja 解析异常: %+v", r)
	}
	floatNear(t, st.Resolved["ja"].HeardFreq, 196.0)

	for _, p := range []string{"/", "/app.js", "/routing-core.js", "/styles.css", "/favicon.svg"} {
		rec := e.serve(http.MethodGet, p, nil)
		if rec.Code != http.StatusOK {
			t.Fatalf("GET %s 状态 %d", p, rec.Code)
		}
		body := rec.Body.Bytes()
		if p == "/" && !bytes.Contains(body, []byte("离线同传控制台")) {
			t.Fatal("首页缺少控制台标题")
		}
		if p == "/app.js" && !bytes.Contains(body, []byte("AudioEngine")) {
			t.Fatal("app.js 内容异常")
		}
		if p == "/routing-core.js" && !bytes.Contains(body, []byte("findCycles")) {
			t.Fatal("routing-core.js 内容异常")
		}
		if (p == "/app.js" || p == "/routing-core.js") &&
			!strings.Contains(rec.Header().Get("Content-Type"), "javascript") {
			t.Fatalf("%s Content-Type 应为 JavaScript MIME，实际 %q", p, rec.Header().Get("Content-Type"))
		}
	}
}

//  1. 公开 fixture 参考环路：sources {en:floor, fr:en, de:fr} + proposal {en:de}
//     必须得到 ["en","de","fr","en"]，与 fixtures/sample.json 完全一致。
func TestFixtureSampleCycleReference(t *testing.T) {
	e := newTestEnv(t)
	raw, err := os.ReadFile(filepath.Join("fixtures", "sample.json"))
	if err != nil {
		t.Fatalf("读取 fixture: %v", err)
	}
	var fx struct {
		Sources       map[string]string `json:"sources"`
		Proposal      map[string]string `json:"proposal"`
		ExpectedCycle []string          `json:"expectedCycle"`
	}
	if err := json.Unmarshal(raw, &fx); err != nil {
		t.Fatalf("解析 fixture: %v", err)
	}

	var seed []RouteChange
	for seat, src := range fx.Sources {
		seed = append(seed, RouteChange{Seat: seat, Source: src})
	}
	st := e.postState("/api/plans", PlanRequest{Operator: "fixture-seed", BaseRevision: 1, Changes: seed})
	if st.Revision != 2 {
		t.Fatalf("播种方案后 revision = %d，期望 2", st.Revision)
	}

	var proposal []RouteChange
	for seat, src := range fx.Proposal {
		proposal = append(proposal, RouteChange{Seat: seat, Source: src})
	}
	status, m := e.request(http.MethodPost, "/api/plans", PlanRequest{
		Operator: "fixture-proposal", BaseRevision: 2, Changes: proposal,
	})
	if status != http.StatusUnprocessableEntity {
		t.Fatalf("环方案应返回 422，实际 %d body=%v", status, m)
	}
	if m["code"] != "cycle-detected" {
		t.Fatalf("错误 code = %v", m["code"])
	}
	cycles := cyclesFrom(t, m)
	if len(cycles) != 1 || !reflect.DeepEqual(cycles[0], fx.ExpectedCycle) {
		t.Fatalf("环路 = %v，期望 %v", cycles, fx.ExpectedCycle)
	}

	// 拒绝后原通路与版本保持不变。
	st = e.state()
	if st.Revision != 2 {
		t.Fatalf("拒绝后 revision = %d，期望仍为 2", st.Revision)
	}
	if st.Routes["en"] != FloorID {
		t.Fatalf("拒绝后 routes.en = %q，期望仍为 floor", st.Routes["en"])
	}
}

// 2. 相互接力成环：整单拒绝并报出完整环路，原通路继续；多环/自环同样覆盖。
func TestCycleRejectionKeepsOriginalPath(t *testing.T) {
	e := newTestEnv(t)

	st := e.postState("/api/plans", PlanRequest{
		Operator: "甲", BaseRevision: 1,
		Changes: []RouteChange{{Seat: "ja", Source: "en"}},
	})
	if st.Revision != 2 {
		t.Fatalf("P1 revision=%d", st.Revision)
	}
	if r := st.Resolved["ja"]; r.Audible != "en" || r.HeardFreq != 329.63 {
		t.Fatalf("P1 后 ja 实际通路异常: %+v", r)
	}

	// 两人操作拼成 EN<->JA 相互接力。
	status, m := e.request(http.MethodPost, "/api/plans", PlanRequest{
		Operator: "乙", BaseRevision: 2,
		Changes: []RouteChange{{Seat: "en", Source: "ja"}, {Seat: "ja", Source: "en"}},
	})
	if status != 422 || m["code"] != "cycle-detected" {
		t.Fatalf("双向环应 422 cycle-detected，实际 %d %v", status, m)
	}
	cycles := cyclesFrom(t, m)
	if !containsCycle(cycles, []string{"en", "ja", "en"}) {
		t.Fatalf("未报出完整双向环路: %v", cycles)
	}

	// 原通路继续工作。
	st = e.state()
	if st.Revision != 2 || st.Routes["ja"] != "en" || st.Routes["en"] != FloorID {
		t.Fatalf("拒绝后状态被改动: rev=%d routes=%v", st.Revision, st.Routes)
	}
	if r := st.Resolved["ja"]; r.Audible != "en" {
		t.Fatalf("旧通路未继续: ja resolved=%+v", r)
	}

	// 一个方案含两个独立环，必须全部指出。
	status, m = e.request(http.MethodPost, "/api/plans", PlanRequest{
		Operator: "丙", BaseRevision: 2,
		Changes: []RouteChange{
			{Seat: "en", Source: "ja"}, {Seat: "ja", Source: "en"},
			{Seat: "ru", Source: "es"}, {Seat: "es", Source: "ru"},
		},
	})
	if status != 422 {
		t.Fatalf("双环方案应 422，实际 %d", status)
	}
	cycles = cyclesFrom(t, m)
	if len(cycles) != 2 ||
		!containsCycle(cycles, []string{"en", "ja", "en"}) ||
		!containsCycle(cycles, []string{"ru", "es", "ru"}) {
		t.Fatalf("应报出两个完整环路，实际 %v", cycles)
	}

	// 自环。
	status, m = e.request(http.MethodPost, "/api/plans", PlanRequest{
		Operator: "丁", BaseRevision: 2,
		Changes: []RouteChange{{Seat: "de", Source: "de"}},
	})
	if status != 422 {
		t.Fatalf("自环应 422，实际 %d", status)
	}
	if cycles := cyclesFrom(t, m); !containsCycle(cycles, []string{"de", "de"}) {
		t.Fatalf("自环报告异常: %v", cycles)
	}

	// 事件顺序中留有三次拒绝记录。
	st = e.state()
	rejects := 0
	for _, ev := range st.Events {
		if ev.Type == "plan.rejected_cycle" {
			rejects++
		}
	}
	if rejects < 3 {
		t.Fatalf("环路拒绝事件数量 = %d，期望至少 3", rejects)
	}
}

// 3. 主持人插话期间换源：插话中全部回原声；结束后恢复的是插话期间提交的新通道。
func TestHostInterruptSwitchDuringInterruptAndRestore(t *testing.T) {
	e := newTestEnv(t)

	// 基线：JA 听 EN（329.63Hz）。
	e.postState("/api/plans", PlanRequest{
		Operator: "甲", BaseRevision: 1,
		Changes: []RouteChange{{Seat: "ja", Source: "en"}},
	})

	// 主持人插话开始。
	st := e.postState("/api/host", map[string]any{"active": true, "operator": "主持人"})
	if !st.Host.Active {
		t.Fatal("host 应为 active")
	}
	for _, s := range st.Seats {
		r := st.Resolved[s.ID]
		if r.Audible != FloorID || r.Reason != "host-override" {
			t.Fatalf("插话期间席位 %s 未临时回原声: %+v", s.ID, r)
		}
	}
	floatNear(t, st.Resolved["ja"].HeardFreq, 196.0)

	// 插话期间提交换源 JA -> FR（440Hz），版本从 r2 到 r3。
	st = e.postState("/api/plans", PlanRequest{
		Operator: "甲", BaseRevision: 2,
		Changes: []RouteChange{{Seat: "ja", Source: "fr"}},
	})
	if st.Revision != 3 || st.Routes["ja"] != "fr" {
		t.Fatalf("插话期间换源未保存: rev=%d routes.ja=%s", st.Revision, st.Routes["ja"])
	}
	// 但听觉覆盖仍在：JA 实际还是原声。
	if r := st.Resolved["ja"]; r.Audible != FloorID || r.Reason != "host-override" {
		t.Fatalf("插话覆盖应优先于新路由: %+v", r)
	}

	// 插话结束：恢复“当前配置通道” FR，而不是旧的 EN。
	st = e.postState("/api/host", map[string]any{"active": false, "operator": "主持人"})
	if st.Host.Active {
		t.Fatal("host 应已结束")
	}
	r := st.Resolved["ja"]
	if r.Audible != "fr" || r.Reason != "route" {
		t.Fatalf("结束后应恢复插话期间配置的 FR，实际 %+v", r)
	}
	floatNear(t, r.HeardFreq, 440.0)

	// 事件顺序：host.start →（插话中的）plan.committed → host.end。
	types := map[string]int{}
	var order []string
	for _, ev := range st.Events {
		order = append(order, ev.Type)
		types[ev.Type]++
	}
	if types["host.start"] != 1 || types["host.end"] != 1 {
		t.Fatalf("主持人事件数量异常: %v", types)
	}
	idxStart, idxEnd, idxCommit := -1, -1, -1
	for i, ty := range order {
		switch ty {
		case "host.start":
			idxStart = i
		case "plan.committed":
			if idxStart >= 0 {
				idxCommit = i
			}
		case "host.end":
			idxEnd = i
		}
	}
	if !(idxStart >= 0 && idxStart < idxCommit && idxCommit < idxEnd) {
		t.Fatalf("消息顺序错误: start=%d commit=%d end=%d order=%v", idxStart, idxCommit, idxEnd, order)
	}
}

// 4. 席位下线级联直接+间接依赖者回原声；重新上线不自动恢复；显式方案可恢复。
func TestOfflineCascadeAndNoSilentRestore(t *testing.T) {
	e := newTestEnv(t)

	// 链：JA->EN，FR->JA（FR 间接依赖 EN）。
	st := e.postState("/api/plans", PlanRequest{
		Operator: "讲师", BaseRevision: 1,
		Changes: []RouteChange{
			{Seat: "ja", Source: "en"},
			{Seat: "fr", Source: "ja"},
		},
	})
	if st.Revision != 2 {
		t.Fatalf("建链后 revision=%d", st.Revision)
	}
	if r := st.Resolved["fr"]; r.Audible != "ja" {
		t.Fatalf("建链后 FR 应听到 JA 频道，实际 %+v", r)
	}
	floatNear(t, st.Resolved["fr"].HeardFreq, 392.0)

	// EN 下线。
	st = e.postState("/api/presence", map[string]any{"seat": "en", "online": false, "operator": "讲师"})
	en := st.Seats[0]
	if en.ID != "en" || en.Online {
		t.Fatal("EN 在线标志应为 false")
	}
	if st.Routes["ja"] != FloorID || st.Routes["fr"] != FloorID {
		t.Fatalf("级联回退未生效: ja=%s fr=%s", st.Routes["ja"], st.Routes["fr"])
	}
	if st.Revision != 3 {
		t.Fatalf("下线回退应推进方案版本到 r3，实际 r%d", st.Revision)
	}
	if len(st.Fallbacks) != 1 {
		t.Fatalf("应生成 1 条回退记录，实际 %d", len(st.Fallbacks))
	}
	rec := st.Fallbacks[0]
	if len(rec.OfflineSeats) != 1 || rec.OfflineSeats[0] != "en" || len(rec.Rewrites) != 2 {
		t.Fatalf("回退记录内容异常: %+v", rec)
	}
	if rec.Rewrites[0].Seat != "ja" || rec.Rewrites[0].From != "en" || rec.Rewrites[0].To != FloorID {
		t.Fatalf("直接依赖回退记录异常: %+v", rec.Rewrites[0])
	}
	if rec.Rewrites[1].Seat != "fr" || rec.Rewrites[1].From != "ja" || rec.Rewrites[1].To != FloorID {
		t.Fatalf("间接依赖回退记录异常: %+v", rec.Rewrites[1])
	}
	if r := st.Resolved["fr"]; r.Audible != FloorID || r.HeardFreq != 196.0 {
		t.Fatalf("级联后 FR 应听原声 196，实际 %+v", r)
	}

	// EN 重新上线：不得偷偷恢复旧接力。
	st = e.postState("/api/presence", map[string]any{"seat": "en", "online": true, "operator": "讲师"})
	if !st.Seats[0].Online {
		t.Fatal("EN 应已恢复在线")
	}
	if st.Routes["ja"] != FloorID || st.Routes["fr"] != FloorID {
		t.Fatalf("重新上线后旧接力被偷偷恢复: ja=%s fr=%s", st.Routes["ja"], st.Routes["fr"])
	}
	if st.Revision != 3 {
		t.Fatalf("上线不应推进方案版本，实际 r%d", st.Revision)
	}
	if r := st.Resolved["fr"]; r.Audible != FloorID {
		t.Fatalf("上线后 FR 仍应听原声，实际 %+v", r)
	}

	// 显式提交恢复方案（基于 r3）。
	st = e.postState("/api/plans", PlanRequest{
		Operator: "讲师", BaseRevision: 3,
		Changes: []RouteChange{
			{Seat: "ja", Source: "en"},
			{Seat: "fr", Source: "ja"},
		},
	})
	if st.Revision != 4 || st.Routes["fr"] != "ja" {
		t.Fatalf("显式恢复失败: rev=%d routes=%v", st.Revision, st.Routes)
	}
	if r := st.Resolved["fr"]; r.Audible != "ja" || r.HeardFreq != 392.0 {
		t.Fatalf("恢复后 FR 应听到 JA 392Hz，实际 %+v", r)
	}
}

// 5. 两名译员同改一个席位：过时提交 409 并带回当前状态；rebase 后成功。
func TestRevisionConflictAndRebase(t *testing.T) {
	e := newTestEnv(t)

	// A 基于 r1 提交 DE->EN。
	st := e.postState("/api/plans", PlanRequest{
		Operator: "译员A", BaseRevision: 1,
		Changes: []RouteChange{{Seat: "de", Source: "en"}},
	})
	if st.Revision != 2 || st.Routes["de"] != "en" {
		t.Fatalf("A 提交异常: rev=%d de=%s", st.Revision, st.Routes["de"])
	}

	// B 仍基于 r1 提交 DE->JA：必须被明确拒绝。
	status, m := e.request(http.MethodPost, "/api/plans", PlanRequest{
		Operator: "译员B", BaseRevision: 1,
		Changes: []RouteChange{{Seat: "de", Source: "ja"}},
	})
	if status != http.StatusConflict || m["code"] != "revision-conflict" {
		t.Fatalf("过时提交应 409 revision-conflict，实际 %d %v", status, m)
	}
	if m["currentRevision"].(float64) != 2 {
		t.Fatalf("冲突响应 currentRevision = %v，期望 2", m["currentRevision"])
	}
	conflictState, ok := m["state"].(map[string]any)
	if !ok || conflictState["revision"].(float64) != 2 {
		t.Fatalf("冲突响应应带回当前 state: %v", m["state"])
	}
	// B 的修改绝不能落库。
	st = e.state()
	if st.Routes["de"] != "en" {
		t.Fatalf("被拒绝的 B 修改污染了生效路由: de=%s", st.Routes["de"])
	}

	// B 保留草稿选择，基于 r2 合并重提。
	st = e.postState("/api/plans", PlanRequest{
		Operator: "译员B", BaseRevision: 2,
		Changes: []RouteChange{{Seat: "de", Source: "ja"}},
	})
	if st.Revision != 3 || st.Routes["de"] != "ja" {
		t.Fatalf("B rebase 重提异常: rev=%d de=%s", st.Revision, st.Routes["de"])
	}
	if r := st.Resolved["de"]; r.Audible != "ja" || r.HeardFreq != 392.0 {
		t.Fatalf("B 生效后 DE 应听到 JA 392Hz: %+v", r)
	}
}

// 6. 同一基点的并发提交：CAS 保证恰好一个成功，其余全部 409。
func TestConcurrentSameBaseExactlyOneWins(t *testing.T) {
	e := newTestEnv(t)
	const n = 10
	var wg sync.WaitGroup
	var mu sync.Mutex
	accepted, conflicts, other := 0, 0, 0
	// 只选 DE 之外的合法源，避免自环 422 干扰 CAS 竞态断言。
	sources := []string{"en", "ja", "fr", "ru", "es"}
	for i := 0; i < n; i++ {
		wg.Add(1)
		go func(i int) {
			defer wg.Done()
			body, _ := json.Marshal(PlanRequest{
				Operator: "并发", BaseRevision: 1,
				Changes: []RouteChange{{Seat: "de", Source: sources[i%len(sources)]}},
			})
			req := httptest.NewRequest(http.MethodPost, "/api/plans", bytes.NewReader(body))
			req.Header.Set("Content-Type", "application/json")
			rec := httptest.NewRecorder()
			e.handler.ServeHTTP(rec, req)
			mu.Lock()
			defer mu.Unlock()
			switch rec.Code {
			case http.StatusOK:
				accepted++
			case http.StatusConflict:
				conflicts++
			default:
				other++
				t.Errorf("并发提交意外状态码 %d body=%s", rec.Code, rec.Body.String())
			}
		}(i)
	}
	wg.Wait()
	if other != 0 || accepted != 1 || conflicts != n-1 {
		t.Fatalf("并发结果异常: accepted=%d conflicts=%d other=%d，期望 1 / %d / 0", accepted, conflicts, other, n-1)
	}
	st := e.state()
	if st.Revision != 2 {
		t.Fatalf("并发后 revision = %d，期望 2", st.Revision)
	}
}

// 7. 已生效方案与回退状态落盘，重新打开存储后仍在。
func TestStatePersistedAndReopened(t *testing.T) {
	dir := t.TempDir()
	store1, err := OpenStore(dir)
	if err != nil {
		t.Fatal(err)
	}
	if _, apiErr := store1.SubmitPlan(PlanRequest{
		Operator: "持久化", BaseRevision: 1,
		Changes: []RouteChange{{Seat: "ja", Source: "en"}, {Seat: "fr", Source: "ja"}},
	}); apiErr != nil {
		t.Fatalf("SubmitPlan: %v", apiErr)
	}
	if _, apiErr := store1.SetPresence("en", false, "讲师"); apiErr != nil {
		t.Fatalf("SetPresence: %v", apiErr)
	}
	if _, err := os.Stat(filepath.Join(dir, "state.json")); err != nil {
		t.Fatalf("state.json 未生成: %v", err)
	}
	if info, err := os.Stat(filepath.Join(dir, "audit.jsonl")); err != nil || info.Size() == 0 {
		t.Fatalf("audit.jsonl 缺失或为空: %v", err)
	}

	store2, err := OpenStore(dir)
	if err != nil {
		t.Fatalf("重新打开存储: %v", err)
	}
	st := store2.Snapshot()
	if st.Revision != 3 {
		t.Fatalf("重开后 revision=%d，期望 3", st.Revision)
	}
	if st.Routes["ja"] != FloorID || st.Routes["fr"] != FloorID {
		t.Fatalf("重开后级联路由丢失: %v", st.Routes)
	}
	if len(st.Fallbacks) != 1 || st.Seats[0].Online {
		t.Fatalf("重开后回退记录/在线状态异常: %+v %+v", st.Fallbacks, st.Seats[0])
	}
}

// 8. Reset 回到初始环境。
func TestResetReturnsToInitial(t *testing.T) {
	e := newTestEnv(t)
	e.postState("/api/plans", PlanRequest{
		Operator: "x", BaseRevision: 1,
		Changes: []RouteChange{{Seat: "ja", Source: "en"}},
	})
	e.postState("/api/host", map[string]any{"active": true})
	e.postState("/api/presence", map[string]any{"seat": "en", "online": false})

	st := e.postState("/api/reset", map[string]any{"operator": "测试重置"})
	if st.Revision != 1 {
		t.Fatalf("reset 后 revision=%d，期望 1", st.Revision)
	}
	if st.Host.Active {
		t.Fatal("reset 后主持人状态应关闭")
	}
	if len(st.Fallbacks) != 0 {
		t.Fatal("reset 后回退记录应清空")
	}
	for _, s := range st.Seats {
		if !s.Online || st.Routes[s.ID] != FloorID {
			t.Fatalf("reset 后席位 %s 状态异常 online=%v route=%s", s.ID, s.Online, st.Routes[s.ID])
		}
	}
	if last := st.Events[len(st.Events)-1]; last.Type != "state.reset" {
		t.Fatalf("最后事件应为 state.reset，实际 %s", last.Type)
	}
}

// 9. /api/events?after= 增量消息顺序。
func TestEventsAfter(t *testing.T) {
	e := newTestEnv(t)
	e.postState("/api/plans", PlanRequest{
		Operator: "x", BaseRevision: 1,
		Changes: []RouteChange{{Seat: "ja", Source: "en"}},
	})
	_, m := e.request(http.MethodGet, "/api/events?after=0", nil)
	raw, _ := json.Marshal(m["events"])
	var out []Event
	if err := json.Unmarshal(raw, &out); err != nil {
		t.Fatal(err)
	}
	if len(out) < 2 {
		t.Fatalf("事件数量过少: %d", len(out))
	}
	last := out[len(out)-1]

	_, m2 := e.request(http.MethodGet, "/api/events?after="+strconv.FormatInt(last.Seq, 10), nil)
	raw2, _ := json.Marshal(m2["events"])
	var out2 []Event
	if err := json.Unmarshal(raw2, &out2); err != nil {
		t.Fatal(err)
	}
	if len(out2) != 0 {
		t.Fatalf("after=%d 后不应有事件，实际 %d", last.Seq, len(out2))
	}
}
