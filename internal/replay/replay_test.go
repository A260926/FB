package replay

import (
	"encoding/json"
	"os"
	"path/filepath"
	"runtime"
	"testing"

	"stagecue/internal/core"
)

// TestAllBuiltinScriptsPass 运行网页/CLI 共用的全部可控消息脚本，
// 任何一条断言失败都会让 go test 失败。
func TestAllBuiltinScriptsPass(t *testing.T) {
	reports := RunAll()
	if len(reports) != 3 {
		t.Fatalf("期望 3 个验证主题，实际 %d", len(reports))
	}
	scriptCount := 0
	for _, sr := range reports {
		if !sr.Pass {
			t.Errorf("主题 %s 未通过", sr.ID)
		}
		for _, sp := range sr.Scripts {
			scriptCount++
			if !sp.Pass {
				t.Errorf("脚本 %s 未通过：", sp.ID)
				for _, c := range sp.Checks {
					if !c.Pass {
						t.Errorf("  ✗ %s (%s): %s", c.ID, c.Name, c.Detail)
					}
				}
			}
		}
	}
	if scriptCount != 4 {
		t.Fatalf("期望 4 个脚本（race 含两种顺序），实际 %d", scriptCount)
	}
}

// TestScenarioDTOsExposeMessages 确保浏览器回放面板能拿到完整脚本与断言元数据。
func TestScenarioDTOsExposeMessages(t *testing.T) {
	dto := ScenarioDTOs()
	if len(dto) != 3 {
		t.Fatalf("DTO 主题数=%d", len(dto))
	}
	for _, sc := range dto {
		if len(sc.Scripts) == 0 {
			t.Errorf("主题 %s 没有脚本", sc.ID)
		}
		for _, s := range sc.Scripts {
			if len(s.Messages) == 0 || len(s.Checks) == 0 {
				t.Errorf("脚本 %s 消息/断言为空", s.ID)
			}
		}
	}
	steps, st := RunPrefix("handoff-sword-c1-to-c3", 5)
	if st == nil || len(steps) != 5 {
		t.Fatalf("RunPrefix 异常 steps=%d st=%v", len(steps), st == nil)
	}
	if !steps[3].Outcome.Accepted {
		t.Fatal("前缀第 4 条（c1 口令）应被接受")
	}
}

// TestFixtureSampleLateGenerationRemainBlocked 直接消费任务提供的
// fixtures/sample.json 公开约定：action.generation=2 时，
// lateReady(person=a, generation=1) 的迟到确认必须 remain-blocked。
func TestFixtureSampleLateGenerationRemainBlocked(t *testing.T) {
	_, thisFile, _, ok := runtime.Caller(0)
	if !ok {
		t.Fatal("无法定位测试文件")
	}
	repoRoot := filepath.Clean(filepath.Join(filepath.Dir(thisFile), "..", ".."))
	raw, err := os.ReadFile(filepath.Join(repoRoot, "fixtures", "sample.json"))
	if err != nil {
		t.Skipf("跳过 fixture 约定测试：%v", err)
	}

	var sample struct {
		Action struct {
			ID         string   `json:"id"`
			Generation int      `json:"generation"`
			Partners   []string `json:"partners"`
			Prop       string   `json:"prop"`
		} `json:"action"`
		LateReady struct {
			Person     string `json:"person"`
			Generation int    `json:"generation"`
		} `json:"lateReady"`
		Expected string `json:"expected"`
	}
	if err := json.Unmarshal(raw, &sample); err != nil {
		t.Fatalf("解析 sample.json 失败: %v", err)
	}
	if sample.Expected != "remain-blocked" {
		t.Fatalf("fixture 期望变化：expected=%q", sample.Expected)
	}
	if len(sample.Action.Partners) != 2 || sample.LateReady.Person != "a" {
		t.Fatalf("fixture 字段不符合预期: %+v", sample)
	}

	// 按 fixture 构造最小会话：一个动作 fight1、两名搭档 a/b、道具 sword。
	s := core.NewState(
		[]*core.Zone{{ID: "zone-1", Name: "安全区"}},
		[]*core.Prop{{ID: sample.Action.Prop, Name: "训练剑"}},
		[]*core.Card{{
			ID:          sample.Action.ID,
			Tag:         "fixture",
			Title:       "合成打斗动作",
			PartnerA:    sample.Action.Partners[0],
			PartnerB:    sample.Action.Partners[1],
			PairVersion: 1,
			ZoneID:      "zone-1",
			PropIDs:     []string{sample.Action.Prop},
			Chain:       []core.Action{{ID: sample.Action.ID + "-step", Title: "接触动作"}},
			Step:        0,
			Status:      "active",
		}},
	)
	card := s.FindCard(sample.Action.ID)
	if card == nil || card.Round.Generation != 1 {
		t.Fatal("fixture 卡片初始轮应为第 1 代")
	}

	// 一次停演-恢复把当前代次推进到 fixture 声明的 generation=2。
	if out := core.Reduce(s, core.Msg{Type: core.MsgStop, By: "fixture 停演"}); !out.Accepted {
		t.Fatalf("停演失败: %s", out.Reason)
	}
	if out := core.Reduce(s, core.Msg{Type: core.MsgResume, By: "fixture 恢复"}); !out.Accepted {
		t.Fatalf("恢复失败: %s", out.Reason)
	}
	card = s.FindCard(sample.Action.ID)
	if card.Round.Generation != sample.Action.Generation {
		t.Fatalf("当前代次=%d，fixture 声明=%d", card.Round.Generation, sample.Action.Generation)
	}

	// 第 2 代里 b 与场务已确认，只缺 a —— 此时第 1 代的 a 迟到就绪到达。
	if out := core.Reduce(s, core.Msg{Type: core.MsgConfirm, Card: card.ID, Role: "b", By: "b"}); !out.Accepted {
		t.Fatalf("b 确认失败: %s", out.Reason)
	}
	if out := core.Reduce(s, core.Msg{Type: core.MsgConfirmZone, Card: card.ID, By: "场务"}); !out.Accepted {
		t.Fatalf("场务确认失败: %s", out.Reason)
	}
	late := core.Reduce(s, core.Msg{
		Type:       core.MsgConfirm,
		Card:       card.ID,
		Role:       sample.LateReady.Person,
		Generation: sample.LateReady.Generation,
		By:         "a（旧代迟到）",
	})
	if late.Accepted || late.Code != core.CodeStaleGeneration {
		t.Fatalf("旧代迟到就绪必须被 stale_generation 拒绝，实际 accepted=%v code=%s", late.Accepted, late.Code)
	}

	// 关键结论：动作仍然 remain-blocked（缺当前代的 a 确认），口令被拒。
	blockers := core.CueBlockers(s, card)
	foundNeedA := false
	for _, b := range blockers {
		if b.Code == core.CodeNeedA {
			foundNeedA = true
		}
	}
	if !foundNeedA {
		t.Fatalf("fixture 期望 remain-blocked，但 blockers=%+v", blockers)
	}
	cueOut := core.Reduce(s, core.Msg{Type: core.MsgCue, Card: card.ID})
	if cueOut.Accepted {
		t.Fatal("旧代迟到确认不得解除门控，口令不应发出")
	}
}
