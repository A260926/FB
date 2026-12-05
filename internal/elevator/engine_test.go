package elevator

import (
	"encoding/json"
	"os"
	"path/filepath"
	"testing"
)

// replayDir 是随仓库分发的三个教学场景回放（相对于包测试工作目录 internal/elevator）。
const replayDir = "../../web/replays"

func loadScenario(t *testing.T, name string) *ReplayDoc {
	t.Helper()
	doc, err := LoadReplayFile(filepath.Join(replayDir, name+".json"))
	if err != nil {
		t.Fatalf("加载场景 %s 失败: %v", name, err)
	}
	return doc
}

func mustApply(t *testing.T, e *Engine, a Action) {
	t.Helper()
	if err := e.Apply(a); err != nil {
		t.Fatalf("Apply(%+v) 失败: %v", a, err)
	}
}

// TestBundledScenariosChecks 运行三个教学场景回放，要求其中所有内联断言通过。
// 这些断言覆盖“每个请求的归属”和“承诺停站的变化”。
func TestBundledScenariosChecks(t *testing.T) {
	for _, name := range []string{"reverse_same_floor", "near_stop_cancel", "loaded_fault"} {
		t.Run(name, func(t *testing.T) {
			doc := loadScenario(t, name)
			_, results, err := RunDoc(doc)
			if err != nil {
				t.Fatalf("回放执行失败: %v", err)
			}
			failed := 0
			for _, cr := range results {
				if !cr.Pass {
					failed++
					t.Errorf("frame=%d %s 断言失败: %s", cr.FrameIndex, cr.Type, cr.Detail)
				}
			}
			if failed > 0 {
				t.Fatalf("%s: %d/%d 条断言失败", name, failed, len(results))
			}
			if len(results) == 0 {
				t.Fatalf("%s 没有任何断言", name)
			}
		})
	}
}

// TestReplayDeterminism 同一回放运行两次，状态+日志指纹必须完全一致，
// 证明保存的回放可以重现相同步序。
func TestReplayDeterminism(t *testing.T) {
	for _, name := range []string{"reverse_same_floor", "near_stop_cancel", "loaded_fault"} {
		t.Run(name, func(t *testing.T) {
			doc := loadScenario(t, name)
			e1, r1, err := RunDoc(doc)
			if err != nil {
				t.Fatal(err)
			}
			e2, r2, err := RunDoc(doc)
			if err != nil {
				t.Fatal(err)
			}
			if e1.Signature() != e2.Signature() {
				t.Fatalf("%s 两次回放状态指纹不一致", name)
			}
			if len(r1) != len(r2) {
				t.Fatalf("检查结果数量不一致: %d vs %d", len(r1), len(r2))
			}
			for i := range r1 {
				if r1[i].Pass != r2[i].Pass || r1[i].Detail != r2[i].Detail {
					t.Fatalf("第 %d 条检查结果不确定: %+v vs %+v", i, r1[i], r2[i])
				}
			}
		})
	}
}

// TestSavedSessionScriptReplays 模拟“保存回放”：把一段在线会话的纯 Action 脚本
// （含 step）序列化为 ReplayDoc 再运行，必须得到与原引擎一致的指纹。
func TestSavedSessionScriptReplays(t *testing.T) {
	e := New(8)
	actions := []Action{
		{Type: "place_car", CarID: "A", Floor: 3},
		{Type: "hall_call", Floor: 5, Dir: Up, ID: "H1"},
		{Type: "step"},
		{Type: "step"},
		{Type: "cancel_hall", RequestID: "H1"},
	}
	for _, a := range actions {
		if err := e.Apply(a); err != nil {
			t.Fatalf("应用 %+v 失败: %v", a, err)
		}
	}
	doc := &ReplayDoc{Format: ReplayFormat, Title: "保存的会话", Actions: actions}
	e2, _, err := RunDoc(doc)
	if err != nil {
		t.Fatal(err)
	}
	if e.Signature() != e2.Signature() {
		t.Fatal("保存的 Action 脚本重放后步序/状态不一致")
	}
}

// TestNoInstantReversal 核心不变量：A 在 3F 上行、已承诺 [5] 时，
// 新的反向/后方请求不得改变 A 的方向与既有承诺顺序。
func TestNoInstantReversal(t *testing.T) {
	e := New(8)
	mustApply(t, e, Action{Type: "place_car", CarID: "A", Floor: 3})
	mustApply(t, e, Action{Type: "hall_call", Floor: 5, Dir: Up, ID: "Hup"})
	a := e.car("A")
	if got := stopFloors(a.Committed); !intSliceEqual(got, []int{5}) {
		t.Fatalf("初始承诺应为 [5]，实际 %v", got)
	}
	mustApply(t, e, Action{Type: "step"}) // 3→4
	if a.Floor != 4 {
		t.Fatalf("期望 A 在 4F，实际 %d", a.Floor)
	}
	mustApply(t, e, Action{Type: "hall_call", Floor: 4, Dir: Down, ID: "Hdown"})
	if a.Dir != Up {
		t.Fatalf("新反向请求导致方向变为 %q（瞬间掉头）", a.Dir)
	}
	if got := stopFloors(a.Committed); !intSliceEqual(got, []int{5}) {
		t.Fatalf("既有前方承诺被改变: %v", got)
	}
	r := e.request("Hdown")
	if r == nil || (r.OwnerCar != "A" && r.OwnerCar != "B") {
		t.Fatalf("Hdown 应有归属，实际 %+v", r)
	}
	mustApply(t, e, Action{Type: "step"}) // 4→5 到站
	if a.Mode != ModeStopped || a.StopFloor != 5 {
		t.Fatalf("A 应在 5F 待开门，mode=%s stop=%d", a.Mode, a.StopFloor)
	}
}

// TestEarlyCancelRemovesCommitted 距停站尚远时取消厅呼，承诺停站应被移除。
func TestEarlyCancelRemovesCommitted(t *testing.T) {
	e := New(8)
	mustApply(t, e, Action{Type: "place_car", CarID: "A", Floor: 1})
	mustApply(t, e, Action{Type: "hall_call", Floor: 5, Dir: Up, ID: "H1"})
	a := e.car("A")
	if got := stopFloors(a.Committed); !intSliceEqual(got, []int{5}) {
		t.Fatalf("承诺应为 [5]，实际 %v", got)
	}
	mustApply(t, e, Action{Type: "cancel_hall", RequestID: "H1"})
	if r := e.request("H1"); r.Status != ReqCancelled || r.OwnerCar != "" {
		t.Fatalf("H1 应 cancelled 且释放归属，实际 status=%s owner=%q", r.Status, r.OwnerCar)
	}
	if len(a.Committed) != 0 {
		t.Fatalf("远距离取消后 5F 承诺应移除，实际 %v", stopFloors(a.Committed))
	}
}

// TestNearStopCancelLocksCommitment 临近（相距 1 层）取消时，请求撤销但承诺锁定保留。
func TestNearStopCancelLocksCommitment(t *testing.T) {
	e := New(8)
	mustApply(t, e, Action{Type: "place_car", CarID: "A", Floor: 3})
	mustApply(t, e, Action{Type: "hall_call", Floor: 5, Dir: Up, ID: "H1"})
	mustApply(t, e, Action{Type: "step"}) // 3→4，距 5F 一层
	if e.car("A").Floor != 4 {
		t.Fatal("前置移动未到达 4F")
	}
	mustApply(t, e, Action{Type: "cancel_hall", RequestID: "H1"})
	a := e.car("A")
	if e.request("H1").Status != ReqCancelled {
		t.Fatal("H1 应取消")
	}
	if got := stopFloors(a.Committed); !intSliceEqual(got, []int{5}) {
		t.Fatalf("临近取消应保留锁定的 5F 承诺，实际 %v", got)
	}
	if !a.Committed[0].Locked || !a.Committed[0].Retained {
		t.Fatalf("保留的空停站应标记 locked+retained: %+v", a.Committed[0])
	}
	// 继续推进：车仍到达 5F 并完成停站，然后承诺移除。
	mustApply(t, e, Action{Type: "step"}) // 4→5 到站
	if a.Mode != ModeStopped {
		t.Fatalf("锁定承诺应仍执行到站，mode=%s", a.Mode)
	}
	mustApply(t, e, Action{Type: "step"}) // 开门
	mustApply(t, e, Action{Type: "step"}) // 服务（无人）
	mustApply(t, e, Action{Type: "step"}) // 关门
	if len(a.Committed) != 0 {
		t.Fatalf("停站执行后承诺应移除，实际 %v", stopFloors(a.Committed))
	}
}

// TestCancelBoardedRejected 已登乘请求不能按厅呼取消删除，轿内目的层保留。
func TestCancelBoardedRejected(t *testing.T) {
	e := New(8)
	mustApply(t, e, Action{Type: "place_car", CarID: "A", Floor: 1})
	mustApply(t, e, Action{Type: "hall_call", Floor: 2, Dir: Up, ID: "H1"})
	for i := 0; i < 3; i++ { // 到站、开门、服务登乘
		mustApply(t, e, Action{Type: "step"})
	}
	r := e.request("H1")
	if r.Status != ReqBoarded || r.PassengerID == "" {
		t.Fatalf("H1 应已登乘，status=%s", r.Status)
	}
	mustApply(t, e, Action{Type: "select_destination", CarID: "A", PassengerID: r.PassengerID, Floor: 7})
	p := e.passenger(r.PassengerID)
	if p.Destination != 7 {
		t.Fatalf("目的层应为 7，实际 %d", p.Destination)
	}
	if err := e.Apply(Action{Type: "cancel_hall", RequestID: "H1"}); err == nil {
		t.Fatal("已登乘厅呼的取消应当被拒绝")
	}
	if p.Destination != 7 {
		t.Fatalf("拒绝取消后目的层被破坏: %d", p.Destination)
	}
}

// TestSameFloorReverseWaitsForMatchingDirection 单轿厢同层反向：
// 上行开门只消上行请求，下行请求留到下行腿。
func TestSameFloorReverseWaitsForMatchingDirection(t *testing.T) {
	e := New(8)
	mustApply(t, e, Action{Type: "place_car", CarID: "A", Floor: 4})
	// 令 B 故障停用，使同层两个方向呼叫都归属 A，聚焦单车方向腿的过滤语义。
	mustApply(t, e, Action{Type: "fault_car", CarID: "B"})
	mustApply(t, e, Action{Type: "hall_call", Floor: 4, Dir: Up, ID: "HU"})
	mustApply(t, e, Action{Type: "hall_call", Floor: 4, Dir: Down, ID: "HD"})
	if e.request("HU").OwnerCar != "A" || e.request("HD").OwnerCar != "A" {
		t.Fatal("B 故障后两个同层呼叫都应归属 A")
	}
	for i := 0; i < 3; i++ { // 到站、开门、服务登乘 HU
		mustApply(t, e, Action{Type: "step"})
	}
	if e.request("HU").Status != ReqBoarded {
		t.Fatalf("HU 应已登乘: %s", e.request("HU").Status)
	}
	if e.request("HD").Status != ReqWaiting {
		t.Fatalf("同层反向 HD 在上行服务后必须仍等待，实际 %s", e.request("HD").Status)
	}
	mustApply(t, e, Action{Type: "select_destination", CarID: "A", Floor: 7})
	// 关门、到 7（3 步）、开门、服务下客、关门、换向并移动到 6（1 步）、
	// 6→5、5→4 到站（2 步）、开门（1 步）、服务登 HD（1 步）= 12 步。
	for i := 0; i < 12; i++ {
		mustApply(t, e, Action{Type: "step"})
	}
	if e.request("HD").Status != ReqBoarded {
		t.Fatalf("HD 应在下行方向服务时登乘，实际 %s", e.request("HD").Status)
	}
}

// TestFaultReassignAndRescue 故障不变量：未登乘请求撤派给 B；
// 轿内乘客进入 rescue_pending 且绝不转移到 B；救援三步后 rescued。
func TestFaultReassignAndRescue(t *testing.T) {
	e := New(8)
	mustApply(t, e, Action{Type: "place_car", CarID: "A", Floor: 3})
	// A 在 3F 接 H1(3↑)，乘客 P1 选 6F，运行到 5F。
	mustApply(t, e, Action{Type: "hall_call", Floor: 3, Dir: Up, ID: "H1"})
	for i := 0; i < 3; i++ { // 到站、开门、服务登乘
		mustApply(t, e, Action{Type: "step"})
	}
	h1 := e.request("H1")
	mustApply(t, e, Action{Type: "select_destination", CarID: "A", PassengerID: h1.PassengerID, Floor: 6})
	mustApply(t, e, Action{Type: "step"}) // 关门
	mustApply(t, e, Action{Type: "step"}) // 3→4
	mustApply(t, e, Action{Type: "step"}) // 4→5
	if e.car("A").Floor != 5 {
		t.Fatalf("A 应在 5F，实际 %d", e.car("A").Floor)
	}
	// 两个未登乘请求：H2(6↑) 并入 A 的 6F 承诺；H3(2↓) 排队反向腿。
	mustApply(t, e, Action{Type: "hall_call", Floor: 6, Dir: Up, ID: "H2"})
	mustApply(t, e, Action{Type: "hall_call", Floor: 2, Dir: Down, ID: "H3"})
	a := e.car("A")
	if got := stopFloors(a.Committed); !intSliceEqual(got, []int{6}) {
		t.Fatalf("故障前 A 承诺应为 [6]，实际 %v", got)
	}
	p1 := e.passenger(h1.PassengerID)
	if p1.Status != PaxOnboard || p1.Destination != 6 {
		t.Fatalf("故障前 P1 状态异常: %+v", p1)
	}

	mustApply(t, e, Action{Type: "fault_car", CarID: "A"})
	if !a.Faulted || a.Rescue == nil || a.Rescue.Stage != "pending" {
		t.Fatalf("A 应故障且救援 pending: %+v", a)
	}
	if p1.Status != PaxRescuePending {
		t.Fatalf("载客故障后 P1 应为 rescue_pending，实际 %s", p1.Status)
	}
	if p1.Destination != 6 {
		t.Fatalf("待救援乘客目的层必须保留，实际 %d", p1.Destination)
	}
	if len(a.Committed) != 0 {
		t.Fatalf("故障后活跃承诺应清空，实际 %v", stopFloors(a.Committed))
	}
	if got := stopFloors(a.FrozenCommitted); !intSliceEqual(got, []int{6}) {
		t.Fatalf("冻结承诺应为 [6]，实际 %v", got)
	}
	for _, id := range []string{"H2", "H3"} {
		r := e.request(id)
		if r.OwnerCar != "B" || r.Status != ReqWaiting {
			t.Fatalf("%s 应归属 B 且仍 waiting，实际 owner=%s status=%s", id, r.OwnerCar, r.Status)
		}
	}
	b := e.car("B")
	// H3(2↓) 在 A 故障前就被方向亲和调度直接分给 B 并形成 [2↓] 承诺；
	// 故障撤派来的 H2(6↑) 与 B 当前下行腿反向，留在池中等待后续上行腿。
	if got := stopFloors(b.Committed); !intSliceEqual(got, []int{2}) {
		t.Fatalf("B 当前下行承诺应为 [2]，实际 %v", got)
	}
	if e.request("H2").OwnerCar != "B" {
		t.Fatal("H2 撤派后应归属 B")
	}
	// 故障轿厢不接受选层。
	if err := e.Apply(Action{Type: "select_destination", CarID: "A", PassengerID: p1.ID, Floor: 8}); err == nil {
		t.Fatal("故障轿厢选层应被拒绝")
	}
	// 不存在“把 P1 挪到 B”的路径：B 上没有任何乘客，P1 仍属于 A。
	for _, p := range e.Passengers {
		if p.CarID == "B" {
			t.Fatalf("故障乘客被直接转移到 B: %+v", p)
		}
	}
	if p1.CarID != "A" {
		t.Fatal("P1 的轿厢归属不应改变")
	}

	mustApply(t, e, Action{Type: "rescue_begin", CarID: "A"})
	for i := 0; i < 3; i++ { // 响应→开门→疏散
		mustApply(t, e, Action{Type: "step"})
	}
	if a.Rescue.Stage != "done" {
		t.Fatalf("救援应完成，阶段=%s", a.Rescue.Stage)
	}
	if p1.Status != PaxRescued {
		t.Fatalf("P1 应为 rescued，实际 %s", p1.Status)
	}
	if p1.Destination != 6 {
		t.Fatal("疏散后目的层记录仍应保留")
	}
	// 全局步同时让 B 推进了若干格，但 B 始终独立服务。
	if b.Floor < 8 {
		t.Logf("B 在救援期间已移动到 %dF（正常并行服务）", b.Floor)
	}
}

// TestFixtureSampleSemantics 读取公开材料 fixtures/sample.json，
// 复现其约定：取消 5F 厅呼后轿内目的层 [7] 不变。
func TestFixtureSampleSemantics(t *testing.T) {
	raw, err := os.ReadFile("../../fixtures/sample.json")
	if err != nil {
		t.Skipf("跳过：无法读取 fixture: %v", err)
	}
	var sample struct {
		Car struct {
			Floor              int   `json:"floor"`
			Direction          Dir   `json:"direction"`
			Committed          []int `json:"committed"`
			InsideDestinations []int `json:"insideDestinations"`
		} `json:"car"`
		CancelHall                 int   `json:"cancelHall"`
		ExpectedInsideDestinations []int `json:"expectedInsideDestinations"`
	}
	if err := json.Unmarshal(raw, &sample); err != nil {
		t.Fatal(err)
	}
	if sample.CancelHall != 5 || !intSliceEqual(sample.ExpectedInsideDestinations, []int{7}) {
		t.Fatalf("fixture 内容与预期不符: %+v", sample)
	}

	// 用引擎动作复现 sample 的同构状态：A 在 3F；已有乘客 P1 目的 7F；
	// 5F 有未登乘厅呼 H5，承诺序列 [5,7]。
	e := New(8)
	mustApply(t, e, Action{Type: "place_car", CarID: "A", Floor: 3})
	p1 := e.newPassenger("A", "H-earlier", 1) // 等价于更早完成的登乘
	p1.Destination = 7
	mustApply(t, e, Action{Type: "hall_call", Floor: sample.CancelHall, Dir: Up, ID: "H5"})
	a := e.car("A")
	if got := stopFloors(a.Committed); !intSliceEqual(got, []int{5, 7}) {
		t.Fatalf("前置承诺应为 [5,7]（样例 committed=[5] + inside=[7]），实际 %v", got)
	}
	// 走到临近（3→4）后取消 5F 厅呼。
	mustApply(t, e, Action{Type: "step"})
	mustApply(t, e, Action{Type: "cancel_hall", RequestID: "H5"})
	after := []int{}
	for _, pp := range e.Passengers {
		if pp.CarID == "A" && pp.Destination > 0 {
			after = append(after, pp.Destination)
		}
	}
	if !intSliceEqual(after, sample.ExpectedInsideDestinations) {
		t.Fatalf("取消厅呼后轿内目的层应为 %v，实际 %v", sample.ExpectedInsideDestinations, after)
	}
	if e.request("H5").Status != ReqCancelled {
		t.Fatal("H5 应为 cancelled")
	}
	if got := stopFloors(a.Committed); !intSliceEqual(got, []int{5, 7}) {
		t.Fatalf("临近取消应保留锁定的 5F 承诺与 7F 目的承诺，实际 %v", got)
	}
}
