package main

import (
	"bytes"
	"encoding/json"
	"math"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// TestMain 把持久化文件重定向到临时目录，避免测试写脏仓库内的 data/project.json。
func TestMain(m *testing.M) {
	dir, err := os.MkdirTemp("", "editor-data-")
	if err != nil {
		panic(err)
	}
	os.Setenv("APP_DATA_FILE", filepath.Join(dir, "project.json"))
	code := m.Run()
	os.RemoveAll(dir)
	os.Exit(code)
}

func pi(i int) *int { return &i }

func mkProject(n int, initial string, gates ...Gate) Project {
	return Project{ID: "test", Format: pi(1), Qubits: pi(n), Initial: initial, Gates: gates}
}

func approx(t *testing.T, got C, wantR, wantI float64, label string) {
	t.Helper()
	if math.Abs(got.R-wantR) > 1e-12 || math.Abs(got.I-wantI) > 1e-12 {
		t.Fatalf("%s = (%v,%v), want (%v,%v)", label, got.R, got.I, wantR, wantI)
	}
}

func approxF(t *testing.T, got, want float64, label string) {
	t.Helper()
	if math.Abs(got-want) > 1e-12 {
		t.Fatalf("%s = %v, want %v", label, got, want)
	}
}

// TestEditorTarget 覆盖门的目标位/控制位/经典 bit 编辑，以及 Bell 态、相位门的小矩阵期望。
func TestEditorTarget(t *testing.T) {
	inv := 1 / math.Sqrt2

	// Bell：H(q0) -> CNOT(control=0,target=1)，|00> 与 |11> 各 1/sqrt(2)，rho[0][3]=0.5。
	bell := mkProject(2, "00",
		Gate{ID: "h", Op: "H", Target: pi(0)},
		Gate{ID: "cx", Op: "CNOT", Control: pi(0), Target: pi(1)},
	)
	res, err := runProject(&bell)
	if err != nil {
		t.Fatal(err)
	}
	if len(res.Checkpoints) != 3 {
		t.Fatalf("checkpoints = %d, want 3", len(res.Checkpoints))
	}
	final := res.Checkpoints[2]
	if len(final.Branches) != 1 || final.Branches[0].Weight != 1 {
		t.Fatalf("bell must stay a single weight-1 branch: %+v", final.Branches)
	}
	psi := final.Branches[0].Amplitudes
	approx(t, psi[0], inv, 0, "bell psi[0]")
	approx(t, psi[3], inv, 0, "bell psi[3]")
	approx(t, psi[1], 0, 0, "bell psi[1]")
	approx(t, psi[2], 0, 0, "bell psi[2]")
	approx(t, final.Density[0][3], 0.5, 0, "bell rho[0][3]")
	approx(t, final.Density[3][0], 0.5, 0, "bell rho[3][0]")
	approx(t, final.Density[0][0], 0.5, 0, "bell rho[0][0]")

	// 相位门 S：H 后 S 把 |1> 分量乘 i，rho[0][1] = psi0*conj(psi1) = -0.5i。
	phase := mkProject(1, "0",
		Gate{ID: "h", Op: "H", Target: pi(0)},
		Gate{ID: "s", Op: "S", Target: pi(0)},
	)
	res, err = runProject(&phase)
	if err != nil {
		t.Fatal(err)
	}
	pf := res.Checkpoints[2]
	approx(t, pf.Branches[0].Amplitudes[0], inv, 0, "S psi[0]")
	approx(t, pf.Branches[0].Amplitudes[1], 0, inv, "S psi[1] = i/sqrt2")
	approx(t, pf.Density[0][1], 0, -0.5, "S rho[0][1]")
	approx(t, pf.Density[1][0], 0, 0.5, "S rho[1][0]")

	// Z 门只改符号：H -> Z 后 |1> 分量取负，概率不变，rho[0][1] = -0.5。
	zp := mkProject(1, "0",
		Gate{ID: "h", Op: "H", Target: pi(0)},
		Gate{ID: "z", Op: "Z", Target: pi(0)},
	)
	res, err = runProject(&zp)
	if err != nil {
		t.Fatal(err)
	}
	zf := res.Checkpoints[2]
	approx(t, zf.Branches[0].Amplitudes[1], -inv, 0, "Z psi[1]")
	approx(t, zf.Density[0][1], -0.5, 0, "Z rho[0][1]")

	// 目标/控制位编辑的边界：CNOT 控制与目标相同必须报错；缺 target 不能当成 0 号位。
	bad := mkProject(2, "00", Gate{ID: "cx", Op: "CNOT", Control: pi(1), Target: pi(1)})
	if _, err := runProject(&bad); err == nil || !strings.Contains(err.Error(), "cx") {
		t.Fatalf("CNOT control==target must name the gate, got %v", err)
	}
	missing := mkProject(1, "0", Gate{ID: "h", Op: "H"})
	if _, err := runProject(&missing); err == nil {
		t.Fatal("missing target must not be silently treated as qubit 0")
	}
	outOfRange := mkProject(2, "00", Gate{ID: "h", Op: "H", Target: pi(2)})
	if _, err := runProject(&outOfRange); err == nil {
		t.Fatal("target out of range must be rejected")
	}
}

// TestEditorRoundTrip 覆盖保存/导出/重开：门顺序、条件、bit 名称与稳定 id 全部保留。
func TestEditorRoundTrip(t *testing.T) {
	h := newApp()
	p := mkProject(2, "00",
		Gate{ID: "h", Op: "H", Target: pi(0)},
		Gate{ID: "m0", Op: "MEASURE", Target: pi(0), Bit: "m"},
		Gate{ID: "feed", Op: "X", Target: pi(1), If: &Condition{Bit: "m", Equals: pi(1)}},
		Gate{ID: "forget", Op: "FORGET", Bit: "m"},
	)
	body, _ := json.Marshal(p)
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest(http.MethodPost, "/api/project", bytes.NewReader(body)))
	if rec.Code != http.StatusOK {
		t.Fatalf("save = %d: %s", rec.Code, rec.Body.String())
	}

	// GET 回来顺序、id、条件、bit 名一致。
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest(http.MethodGet, "/api/project", nil))
	if rec.Code != 200 {
		t.Fatalf("get = %d", rec.Code)
	}
	var got Project
	if err := json.Unmarshal(rec.Body.Bytes(), &got); err != nil {
		t.Fatal(err)
	}
	if len(got.Gates) != 4 || got.Gates[0].ID != "h" || got.Gates[3].ID != "forget" {
		t.Fatalf("gate order/ids not preserved: %+v", got.Gates)
	}
	if got.Gates[2].If == nil || got.Gates[2].If.Bit != "m" || *got.Gates[2].If.Equals != 1 {
		t.Fatalf("condition not preserved: %+v", got.Gates[2].If)
	}
	if got.Gates[1].Bit != "m" || got.Gates[3].Bit != "m" {
		t.Fatalf("classical bit names not preserved")
	}

	// 导出文件必须能原样重新导入并产生相同数量的 checkpoints。
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest(http.MethodGet, "/api/export", nil))
	if rec.Code != 200 {
		t.Fatalf("export = %d", rec.Code)
	}
	var exported Project
	if err := json.Unmarshal(rec.Body.Bytes(), &exported); err != nil {
		t.Fatal(err)
	}
	eb, _ := json.Marshal(exported)
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest(http.MethodPost, "/api/project", bytes.NewReader(eb)))
	if rec.Code != 200 {
		t.Fatalf("reimport = %d: %s", rec.Code, rec.Body.String())
	}
	runBody, _ := json.Marshal(runRequest{Project: exported})
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest(http.MethodPost, "/api/run", bytes.NewReader(runBody)))
	if rec.Code != 200 {
		t.Fatalf("run imported = %d: %s", rec.Code, rec.Body.String())
	}
	var rr RunResult
	if err := json.Unmarshal(rec.Body.Bytes(), &rr); err != nil {
		t.Fatal(err)
	}
	if len(rr.Checkpoints) != 5 {
		t.Fatalf("imported run checkpoints = %d, want 5", len(rr.Checkpoints))
	}

	// 未知字段必须被拒绝，不能被静默吞掉。
	bad := bytes.NewReader([]byte(`{"id":"x","qubits":1,"initial":"0","gates":[],"bogus":1}`))
	rec = httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest(http.MethodPost, "/api/project", bad))
	if rec.Code != http.StatusUnprocessableEntity {
		t.Fatalf("unknown field = %d, want 422", rec.Code)
	}
}

// TestEditorFailure 覆盖所有非法输入：返回带具体门的错误，且不产生后续状态、不改动已保存项目。
func TestEditorFailure(t *testing.T) {
	cases := []struct {
		name string
		p    Project
	}{
		{"qubits zero", mkProject(0, "")},
		{"qubits too many", mkProject(7, "0000000")},
		{"bad initial length", mkProject(2, "0", Gate{ID: "g", Op: "H", Target: pi(0)})},
		{"bad initial char", mkProject(2, "0x")},
		{"duplicate ids", mkProject(1, "0",
			Gate{ID: "g", Op: "H", Target: pi(0)}, Gate{ID: "g", Op: "X", Target: pi(0)})},
		{"cnot same", mkProject(2, "00", Gate{ID: "cx", Op: "CNOT", Control: pi(0), Target: pi(0)})},
		{"unknown op", mkProject(1, "0", Gate{ID: "ry", Op: "RY", Target: pi(0)})},
		{"measure no bit", mkProject(1, "0", Gate{ID: "m", Op: "MEASURE", Target: pi(0)})},
		{"bad equals value", mkProject(1, "0",
			Gate{ID: "x", Op: "X", Target: pi(0), If: &Condition{Bit: "m", Equals: pi(2)}})},
		{"missing equals", mkProject(1, "0",
			Gate{ID: "x", Op: "X", Target: pi(0), If: &Condition{Bit: "m"}})},
		{"if on measure", mkProject(1, "0",
			Gate{ID: "m", Op: "MEASURE", Target: pi(0), Bit: "m", If: &Condition{Bit: "k", Equals: pi(0)}})},
		{"too many gates", mkProject(1, "0", func() []Gate {
			gs := make([]Gate, 65)
			for i := range gs {
				gs[i] = Gate{ID: "g" + string(rune('a'+i)), Op: "H", Target: pi(0)}
			}
			return gs
		}()...)},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			if _, err := runProject(&c.p); err == nil {
				t.Fatalf("%s: expected rejection", c.name)
			}
		})
	}

	// 超过 8 个 MEASURE。
	ms := make([]Gate, 9)
	for i := range ms {
		ms[i] = Gate{ID: "m" + string(rune('a'+i)), Op: "MEASURE", Target: pi(0), Bit: "b"}
	}
	if _, err := runProject(&Project{ID: "x", Qubits: pi(1), Initial: "0", Gates: ms}); err == nil {
		t.Fatal("9 MEASURE gates must be rejected")
	}

	// 运行期错误：if 读取不存在的 bit、FORGET 不存在的 bit，错误必须带门 id。
	readMissing := mkProject(1, "0", Gate{ID: "g1", Op: "X", Target: pi(0), If: &Condition{Bit: "ghost", Equals: pi(1)}})
	_, err := runProject(&readMissing)
	if err == nil || !strings.Contains(err.Error(), "g1") {
		t.Fatalf("missing if bit must name gate g1, got %v", err)
	}
	forgetMissing := mkProject(1, "0", Gate{ID: "f1", Op: "FORGET", Bit: "ghost"})
	if _, err = runProject(&forgetMissing); err == nil || !strings.Contains(err.Error(), "f1") {
		t.Fatalf("FORGET missing bit must name gate f1, got %v", err)
	}
	// FORGET 之后再 if 读同一个 bit 也是错误。
	afterForget := mkProject(1, "0",
		Gate{ID: "m", Op: "MEASURE", Target: pi(0), Bit: "m"},
		Gate{ID: "f", Op: "FORGET", Bit: "m"},
		Gate{ID: "g", Op: "X", Target: pi(0), If: &Condition{Bit: "m", Equals: pi(1)}},
	)
	if _, err = runProject(&afterForget); err == nil || !strings.Contains(err.Error(), "g") {
		t.Fatalf("reading forgotten bit must fail at gate g, got %v", err)
	}

	// HTTP 层：失败的保存不能改动已存在的项目。
	h := newApp()
	before := httptest.NewRecorder()
	h.ServeHTTP(before, httptest.NewRequest(http.MethodGet, "/api/project", nil))
	badPayload, _ := json.Marshal(mkProject(2, "00", Gate{ID: "dup", Op: "H", Target: pi(0)}, Gate{ID: "dup", Op: "X", Target: pi(0)}))
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, httptest.NewRequest(http.MethodPost, "/api/project", bytes.NewReader(badPayload)))
	if rec.Code != http.StatusUnprocessableEntity {
		t.Fatalf("invalid save = %d, want 422", rec.Code)
	}
	after := httptest.NewRecorder()
	h.ServeHTTP(after, httptest.NewRequest(http.MethodGet, "/api/project", nil))
	if after.Code != 200 || !bytes.Equal(before.Body.Bytes(), after.Body.Bytes()) {
		t.Fatal("failed save must leave the stored project unchanged")
	}
}

// TestEditorIntegration 覆盖端到端调试语义：两次测量、经典覆盖/条件跳过、FORGET 混态与纯态对照。
func TestEditorIntegration(t *testing.T) {
	// 样例线路：H -> CNOT -> MEASURE m -> if m=1 X(q1) -> FORGET(m)。
	sample := mkProject(2, "00",
		Gate{ID: "h", Op: "H", Target: pi(0)},
		Gate{ID: "cx", Op: "CNOT", Control: pi(0), Target: pi(1)},
		Gate{ID: "m0", Op: "MEASURE", Target: pi(0), Bit: "m"},
		Gate{ID: "feed", Op: "X", Target: pi(1), If: &Condition{Bit: "m", Equals: pi(1)}},
		Gate{ID: "forget", Op: "FORGET", Bit: "m"},
	)
	res, err := runProject(&sample)
	if err != nil {
		t.Fatal(err)
	}
	if len(res.Checkpoints) != 6 {
		t.Fatalf("checkpoints = %d, want 6", len(res.Checkpoints))
	}
	final := res.Checkpoints[5]
	// 00 与 10（索引 0 与 2）各半，FORGET 后 classical 里不再有 m。
	if len(final.Branches) != 2 {
		t.Fatalf("branches = %d, want 2", len(final.Branches))
	}
	var w0, w2 float64
	for _, b := range final.Branches {
		if _, ok := b.Classical["m"]; ok {
			t.Fatal("FORGET must remove m from every branch classical record")
		}
		if len(b.History) != 1 || b.History[0].Gate != "m0" {
			t.Fatalf("debug history must survive FORGET: %+v", b.History)
		}
		if math.Abs(b.Amplitudes[0].R-1) < 1e-12 && b.Amplitudes[0].I == 0 {
			w0 = b.Weight
		}
		if math.Abs(b.Amplitudes[2].R-1) < 1e-12 && b.Amplitudes[2].I == 0 {
			w2 = b.Weight
		}
	}
	approxF(t, w0, 0.5, "weight |00>")
	approxF(t, w2, 0.5, "weight |10>")
	approxF(t, final.Branches[0].Weight+final.Branches[1].Weight, 1, "total weight")
	// 混态：对角各 0.5，非对角 rho[0][2] 为 0。
	approx(t, final.Density[0][0], 0.5, 0, "mixed rho[0][0]")
	approx(t, final.Density[2][2], 0.5, 0, "mixed rho[2][2]")
	approx(t, final.Density[0][2], 0, 0, "mixed rho[0][2] must be zero")
	approx(t, final.Density[2][0], 0, 0, "mixed rho[2][0] must be zero")

	// 条件跳过可单独看出：feed 之后（checkpoint 4）m=0 分支保持 |00>，m=1 分支从 |11> 变 |10>。
	afterFeed := res.Checkpoints[4]
	for _, b := range afterFeed.Branches {
		switch b.Classical["m"] {
		case 0:
			approx(t, b.Amplitudes[0], 1, 0, "skipped branch stays |00>")
		case 1:
			approx(t, b.Amplitudes[2], 1, 0, "applied branch becomes |10>")
		default:
			t.Fatalf("unexpected classical record %+v", b.Classical)
		}
	}

	// 对照：只执行 H(q0)，同样是 00/10 各半，但纯态 rho[0][2] = 0.5。
	pure := mkProject(2, "00", Gate{ID: "h", Op: "H", Target: pi(0)})
	pres, err := runProject(&pure)
	if err != nil {
		t.Fatal(err)
	}
	pf := pres.Checkpoints[1]
	approx(t, pf.Density[0][0], 0.5, 0, "pure rho[0][0]")
	approx(t, pf.Density[2][2], 0.5, 0, "pure rho[2][2]")
	approx(t, pf.Density[0][2], 0.5, 0, "pure rho[0][2] must keep coherence 0.5")

	// 两次测量：第二次测量不产生新分支（零结果被丢弃），历史保留两条。
	two := mkProject(1, "0",
		Gate{ID: "h", Op: "H", Target: pi(0)},
		Gate{ID: "ma", Op: "MEASURE", Target: pi(0), Bit: "a"},
		Gate{ID: "mb", Op: "MEASURE", Target: pi(0), Bit: "b"},
	)
	tres, err := runProject(&two)
	if err != nil {
		t.Fatal(err)
	}
	tf := tres.Checkpoints[3]
	if len(tf.Branches) != 2 {
		t.Fatalf("two-measure branches = %d, want 2", len(tf.Branches))
	}
	for _, b := range tf.Branches {
		if len(b.History) != 2 || b.History[0].Gate != "ma" || b.History[1].Gate != "mb" {
			t.Fatalf("history = %+v, want two ordered entries", b.History)
		}
		if b.Classical["a"] != b.Classical["b"] {
			t.Fatalf("second measure must agree with first: %+v", b.Classical)
		}
		approxF(t, b.Weight, 0.5, "two-measure branch weight")
	}

	// 经典覆盖：同名 bit 覆盖后只读最新值；条件被跳过时状态不变但快照仍生成。
	over := mkProject(1, "0",
		Gate{ID: "x1", Op: "X", Target: pi(0)}, // |1>
		Gate{ID: "m", Op: "MEASURE", Target: pi(0), Bit: "m"},
		Gate{ID: "skip", Op: "X", Target: pi(0), If: &Condition{Bit: "m", Equals: pi(0)}},  // m=1，跳过
		Gate{ID: "apply", Op: "X", Target: pi(0), If: &Condition{Bit: "m", Equals: pi(1)}}, // 执行
	)
	ores, err := runProject(&over)
	if err != nil {
		t.Fatal(err)
	}
	skipped := ores.Checkpoints[3]
	if len(skipped.Branches) != 1 {
		t.Fatalf("deterministic measure keeps one branch, got %d", len(skipped.Branches))
	}
	approx(t, skipped.Branches[0].Amplitudes[1], 1, 0, "skipped conditional gate leaves |1>")
	if skipped.After == nil || *skipped.After != "skip" {
		t.Fatal("skipped gate must still produce its own checkpoint")
	}
	done := ores.Checkpoints[4]
	approx(t, done.Branches[0].Amplitudes[0], 1, 0, "applied conditional gate returns to |0>")
	if done.Branches[0].Classical["m"] != 1 {
		t.Fatalf("classical record = %+v", done.Branches[0].Classical)
	}
}
