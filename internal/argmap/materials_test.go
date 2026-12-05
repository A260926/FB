package argmap

import (
	"encoding/json"
	"os"
	"path/filepath"
	"testing"
)

// 与 materials/classroom.json 对应的解析结构（仅取测试需要的字段）。
type materialsFile struct {
	Disclaimer string   `json:"disclaimer"`
	Rules      []string `json:"rules"`
	Templates  []struct {
		ID    string `json:"id"`
		Title string `json:"title"`
		Case  Case   `json:"case"`
		Guide []struct {
			Round  int    `json:"round"`
			Action Action `json:"action"`
		} `json:"guide"`
		Expectations []string `json:"expectations"`
	} `json:"templates"`
}

func loadMaterials(t *testing.T) *materialsFile {
	t.Helper()
	path := filepath.Join("..", "..", "materials", "classroom.json")
	raw, err := os.ReadFile(path)
	if err != nil {
		t.Fatalf("读取课堂材料失败: %v", err)
	}
	var mf materialsFile
	if err := json.Unmarshal(raw, &mf); err != nil {
		t.Fatalf("课堂材料 JSON 非法: %v", err)
	}
	if len(mf.Rules) < 5 || len(mf.Templates) != 2 {
		t.Fatalf("课堂材料应含 5 条规则与 2 个模板")
	}
	return &mf
}

// 按每个模板的 guide 逐轮执行，并核对关键状态预期。
func TestClassroomMaterialsWalkthrough(t *testing.T) {
	mf := loadMaterials(t)
	for _, tpl := range mf.Templates {
		tpl := tpl
		t.Run(tpl.ID, func(t *testing.T) {
			store, err := NewStore(t.TempDir())
			if err != nil {
				t.Fatal(err)
			}
			sess, err := store.CreateSession(&tpl.Case, tpl.Title, tpl.ID)
			if err != nil {
				t.Fatal(err)
			}
			// guide 的第 0 轮是初始说明，第 0 轮快照已由 CreateSession 保存。
			for _, step := range tpl.Guide {
				if step.Round == 0 {
					continue
				}
				if _, err := store.Apply(sess.ID, step.Action); err != nil {
					t.Fatalf("模板 %s 第 %d 轮动作失败: %v", tpl.ID, step.Round, err)
				}
			}
			got, err := store.GetSession(sess.ID)
			if err != nil {
				t.Fatal(err)
			}
			if want := len(tpl.Guide); len(got.Rounds) != want {
				t.Fatalf("模板 %s 应有 %d 轮快照，实际 %d", tpl.ID, want, len(got.Rounds))
			}
			for i, snap := range got.Rounds {
				if snap.Round != i || len(snap.Results) != len(tpl.Case.Nodes)+extraNodes(tpl.ID, i) {
					t.Fatalf("模板 %s 轮次 %d 的快照结构不完整", tpl.ID, i)
				}
			}
			switch tpl.ID {
			case "tpl_burden_withdrawal":
				assertBurdenTemplate(t, got)
			case "tpl_cycle_mutual":
				assertCycleTemplate(t, got)
			}
		})
	}
}

// extraNodes 返回某模板在第 round 轮（0 起）相对初始图新增的节点数。
func extraNodes(tplID string, round int) int {
	if tplID == "tpl_burden_withdrawal" {
		// e3 在第 2 轮加入，之后一直存在。
		if round >= 2 {
			return 1
		}
	}
	if tplID == "tpl_cycle_mutual" {
		// e6 在第 1 轮加入。
		if round >= 1 {
			return 1
		}
	}
	return 0
}

func assertBurdenTemplate(t *testing.T, sess *Session) {
	t.Helper()
	r0 := sess.Rounds[0].Results["c"]
	if r0.Status != StatusEstablished {
		t.Fatalf("第0轮 c 应成立，实际 %s", r0.Status)
	}
	r1 := sess.Rounds[1].Results["c"]
	if r1.Status != StatusEstablished || len(r1.BareExceptions) != 1 {
		t.Fatalf("第1轮裸例外不应推翻 c")
	}
	r3 := sess.Rounds[3].Results
	if r3["c"].Status != StatusDisputed || r3["c"].Burden != BurdenProponent {
		t.Fatalf("第3轮应有争议且责任转移给主张方")
	}
	if r3["x1"].Burden != BurdenNone {
		t.Fatalf("第3条例外已获证，提出方责任应解除")
	}
	r4 := sess.Rounds[4].Results
	if r4["c"].Status != StatusEstablished || r4["x1"].Burden != BurdenProponent {
		t.Fatalf("第4轮撤回例外证据后应恢复成立、责任回移")
	}
	r5 := sess.Rounds[5].Results
	if r5["r1"].Grounded || r5["r1"].Status != StatusUndetermined {
		t.Fatalf("第5轮共享前提撤回应使 r1 未确定")
	}
	if r5["c"].Status != StatusEstablished {
		t.Fatalf("第5轮独立支撑 e2 应维持 c")
	}
	r6 := sess.Rounds[6].Results
	if !r6["r1"].Grounded || r6["c"].Status != StatusEstablished {
		t.Fatalf("第6轮恢复后 r1 应重新接地")
	}
}

func assertCycleTemplate(t *testing.T, sess *Session) {
	t.Helper()
	r0 := sess.Rounds[0].Results
	if r0["p"].Grounded || r0["q"].Grounded || !r0["p"].InCycle {
		t.Fatalf("第0轮循环不应接地且应标记循环")
	}
	if r0["w1"].Status != StatusDisputed || r0["w2"].Status != StatusDisputed {
		t.Fatalf("第0轮互攻双方应保留争议")
	}
	if len(r0["w1"].EffectiveSupports) == 0 || len(r0["w1"].EffectiveAttacks) == 0 {
		t.Fatalf("争议节点须同时展示双方依据")
	}
	r2 := sess.Rounds[2].Results
	if !r2["p"].Grounded || !r2["q"].Grounded {
		t.Fatalf("第2轮外部证据入口应让循环接地")
	}
	r3 := sess.Rounds[3].Results
	if r3["p"].Grounded || r3["q"].Grounded {
		t.Fatalf("第3轮撤回外部证据后循环应失去接地")
	}
	if r3["w1"].Status != StatusDisputed || r3["w2"].Status != StatusDisputed {
		t.Fatalf("互攻争议不应受循环撤回影响")
	}
}

// 材料中的免责声明必须明确这是训练规则而非法律判断。
func TestMaterialsDisclaimer(t *testing.T) {
	mf := loadMaterials(t)
	if mf.Disclaimer == "" {
		t.Fatalf("课堂材料必须包含非法律判断的免责声明")
	}
}
