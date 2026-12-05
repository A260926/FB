package demo

import (
	"encoding/json"
	"os"
	"reflect"
	"testing"

	"fencing-camp/internal/app"
	"fencing-camp/internal/bracket"
)

func TestTranscriptEndToEnd(t *testing.T) {
	tr, err := Run()
	if err != nil {
		t.Fatalf("演示剧本执行失败: %v", err)
	}
	if tr.BracketSize != 16 || len(tr.Players) != 13 {
		t.Fatalf("演示材料应为 13 人 16 位签表")
	}
	// 固定步骤数与关键步骤存在性，防止剧本被无意改坏。
	kinds := map[string]int{}
	for _, s := range tr.Steps {
		kinds[s.Kind]++
	}
	for _, k := range []string{"preview-blocked", "submit-rejected", "revert", "preview-allowed", "sources", "replay"} {
		if kinds[k] == 0 {
			t.Errorf("剧本缺少步骤类型 %s", k)
		}
	}
	// 终局：决赛为王瀚(8) vs 钱锐(2)，下半区半决赛钱锐胜。
	final := tr.FinalView.Rounds[3][0]
	if final.SlotA != 8 || final.SlotB != 2 {
		t.Errorf("决赛阵容应为 8 vs 2，得到 %d vs %d", final.SlotA, final.SlotB)
	}
	semi := tr.FinalView.Rounds[2][1]
	if semi.Winner != 2 || semi.Status != bracket.StatusFinished {
		t.Errorf("下半区半决赛应为钱锐(2) 已确认，得到 %+v", semi)
	}
}

func TestStageARepeatable(t *testing.T) {
	svc := app.New()
	if err := LoadStageA(svc); err != nil {
		t.Fatal(err)
	}
	b, err := svc.Get(DemoID)
	if err != nil {
		t.Fatal(err)
	}
	if b.Size != 16 {
		t.Fatalf("演示签表容量应为 16，得到 %d", b.Size)
	}
	// 三个轮空场保持自动状态。
	for _, idx := range []int{0, 4, 6} {
		if m := b.Rounds[0][idx]; m.Status != bracket.StatusBye || !m.Auto {
			t.Errorf("r1m%d 应为自动轮空，得到 %+v", idx, m)
		}
	}
	// 弃权撤回后 r1m7 应为已录入比分而非弃权状态。
	if m := b.Rounds[0][7]; m.Status != bracket.StatusFinished {
		t.Errorf("r1m7 撤回弃权后应重录为 finished，得到 %s", m.Status)
	}
}

// TestFixturesNotStale 保证提交的固定参考值与代码当前输出一致，
// 防止 fixtures/generated 与领域规则漂移。
func TestFixturesNotStale(t *testing.T) {
	transcript, err := Run()
	if err != nil {
		t.Fatal(err)
	}
	raw, err := os.ReadFile("../../fixtures/generated/demo-transcript.json")
	if err != nil {
		t.Skipf("参考值文件不存在（先运行 go run ./cmd/genfixtures）: %v", err)
	}
	var saved Transcript
	if err := json.Unmarshal(raw, &saved); err != nil {
		t.Fatalf("参考值 JSON 损坏: %v", err)
	}
	if !reflect.DeepEqual(saved, *transcript) {
		t.Fatal("fixtures/generated/demo-transcript.json 已过期，请重新运行 go run ./cmd/genfixtures")
	}

	b, err := bracket.New(Players())
	if err != nil {
		t.Fatal(err)
	}
	rawB, err := os.ReadFile("../../fixtures/generated/bracket-13-reference.json")
	if err != nil {
		t.Skipf("签表参考值不存在: %v", err)
	}
	var savedView bracket.Snapshot
	if err := json.Unmarshal(rawB, &savedView); err != nil {
		t.Fatalf("签表参考值 JSON 损坏: %v", err)
	}
	if !reflect.DeepEqual(savedView, b.View()) {
		t.Fatal("fixtures/generated/bracket-13-reference.json 已过期，请重新生成")
	}
}
