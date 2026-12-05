package bracket

import (
	"errors"
	"fmt"
	"testing"
)

func makePlayers(n int) []Player {
	ps := make([]Player, n)
	for i := range ps {
		ps[i] = Player{Seed: i + 1, Name: fmt.Sprintf("选手%d", i+1)}
	}
	return ps
}

func TestMirrorSeed(t *testing.T) {
	cases := []struct {
		size int
		want []int
	}{
		{8, []int{1, 8, 4, 5, 2, 7, 3, 6}},
		{16, []int{1, 16, 8, 9, 4, 13, 5, 12, 2, 15, 7, 10, 3, 14, 6, 11}},
		{32, []int{1, 32, 16, 17, 8, 25, 9, 24, 4, 29, 13, 20, 5, 28, 12, 21,
			2, 31, 15, 18, 7, 26, 10, 23, 3, 30, 14, 19, 6, 27, 11, 22}},
	}
	for _, c := range cases {
		got := make([]int, c.size)
		for i := range got {
			got[i] = mirrorSeed(i+1, c.size)
		}
		if fmt.Sprint(got) != fmt.Sprint(c.want) {
			t.Errorf("size=%d 镜像序列 = %v, 期望 %v", c.size, got, c.want)
		}
	}
}

func TestNewValidation(t *testing.T) {
	if _, err := New(makePlayers(7)); err == nil {
		t.Error("7 人应被拒绝（下限 8）")
	}
	if _, err := New(makePlayers(33)); err == nil {
		t.Error("33 人应被拒绝（上限 32）")
	}
	ps := makePlayers(10)
	ps[3].Seed = 2 // 与 ps[1] 重复
	if _, err := New(ps); err == nil {
		t.Error("重复种子应被拒绝")
	}
	ps = makePlayers(10)
	ps[0].Name = ""
	if _, err := New(ps); err == nil {
		t.Error("空姓名应被拒绝")
	}
}

func TestBracketSizeAndByes13(t *testing.T) {
	b, err := New(makePlayers(13))
	if err != nil {
		t.Fatal(err)
	}
	if b.Size != 16 || b.TotalRounds != 4 {
		t.Fatalf("13 人应放入 16 位、4 轮签表，得到 size=%d rounds=%d", b.Size, b.TotalRounds)
	}
	// 空位对应镜像序列里的 14、15、16，落在 r1m0、r1m4、r1m6。
	wantBye := map[int]int{0: 1, 4: 2, 6: 3}
	byeCount := 0
	for i, m := range b.Rounds[0] {
		if seed, ok := wantBye[i]; ok {
			if m.Status != StatusBye || !m.Auto || m.Winner != seed {
				t.Errorf("r1m%d 应为种子 %d 的轮空，得到 %+v", i, seed, m)
			}
			byeCount++
		} else if m.Status != StatusPending {
			t.Errorf("r1m%d 应为未录入，得到 %s", i, m.Status)
		}
	}
	if byeCount != 3 {
		t.Errorf("13 人应有 3 个轮空，得到 %d", byeCount)
	}
}

func TestExactPowerOfTwoHasNoByes(t *testing.T) {
	for _, n := range []int{8, 16, 32} {
		b, err := New(makePlayers(n))
		if err != nil {
			t.Fatal(err)
		}
		for i, m := range b.Rounds[0] {
			if m.SlotA == 0 || m.SlotB == 0 {
				t.Errorf("n=%d r1m%d 不应有空位", n, i)
			}
			if m.Status != StatusPending {
				t.Errorf("n=%d r1m%d 不应自动产生状态 %s", n, i, m.Status)
			}
		}
	}
}

func TestByeChainPropagation(t *testing.T) {
	// 8 人签表只放 4 人（通过 8 人名单剔除实现不了，直接构造最小场景：
	// 8 人全在则无轮空；这里用 9 人签表验证多轮轮空链）。
	b, err := New(makePlayers(9))
	if err != nil {
		t.Fatal(err)
	}
	// 9 人 16 位：空位 7 个。r1m0 为 1 号轮空，胜者应自动出现在 r2m0 左槽。
	if b.Rounds[0][0].Winner != 1 {
		t.Fatalf("r1m0 轮空胜者应为 1，得到 %d", b.Rounds[0][0].Winner)
	}
	if b.Rounds[1][0].SlotA != 1 {
		t.Errorf("轮空链未推进：r2m0 左槽应为 1，得到 %d", b.Rounds[1][0].SlotA)
	}
}

func TestDoubleEmptyProducesNoPlayer(t *testing.T) {
	// 合法输入（8..32 人、最小二次幂）下镜像结构保证首轮没有双空位；
	// 但“双空位不得凭空生成选手”是必须守住的领域不变量，
	// 因此这里白盒构造一个双空位场，验证推进、录入与下游行为。
	b, err := New(makePlayers(8))
	if err != nil {
		t.Fatal(err)
	}
	// 把 r1m1 两个槽位掏空，模拟双空位结构。
	b.Rounds[0][1].SlotA, b.Rounds[0][1].SlotB = 0, 0
	b.Propagate()

	m := b.Rounds[0][1]
	if m.Winner != 0 || m.Status != StatusPending {
		t.Errorf("双空位不能生成选手：winner=%d status=%s", m.Winner, m.Status)
	}
	// 双空位不能录入任何成绩或弃权。
	err = b.EnterResult(Entry{Round: 1, Index: 1, ScoreA: 15, ScoreB: 10})
	if !errors.Is(err, ErrDoubleEmpty) {
		t.Errorf("双空位录入比分应返回 ErrDoubleEmpty，得到 %v", err)
	}
	err = b.EnterResult(Entry{Round: 1, Index: 1, Walkover: true, LoserSeed: 1})
	if !errors.Is(err, ErrDoubleEmpty) {
		t.Errorf("双空位录入弃权应返回 ErrDoubleEmpty，得到 %v", err)
	}
	// 双空位向下传播的槽位也必须是空，不会制造幽灵选手。
	if b.Rounds[1][0].SlotB != 0 {
		t.Errorf("双空位的下游槽位必须保持空，得到 %d", b.Rounds[1][0].SlotB)
	}
	// 来源说明应标明上游双空位。
	src, err := b.Sources(2, 0)
	if err != nil {
		t.Fatal(err)
	}
	if src[1].Kind != "empty" || src[1].Seed != 0 {
		t.Errorf("双空位来源应为 empty 且无种子，得到 %+v", src[1])
	}
}

func TestWalkoverIsDistinctFromPending(t *testing.T) {
	b, err := New(makePlayers(8))
	if err != nil {
		t.Fatal(err)
	}
	m := b.Rounds[0][0]
	if m.Status != StatusPending {
		t.Fatalf("初始应为 pending，得到 %s", m.Status)
	}
	if err := b.EnterResult(Entry{Round: 1, Index: 0, Walkover: true, LoserSeed: m.SlotA}); err != nil {
		t.Fatal(err)
	}
	m = b.Rounds[0][0]
	if m.Status != StatusWalkover || m.WalkLoser != m.SlotA || m.Winner != m.SlotB {
		t.Fatalf("弃权状态错误：%+v", m)
	}
	if m.ScoreA != 0 || m.ScoreB != 0 {
		t.Errorf("弃权不应携带比分")
	}
	// 撤回弃权：回到 pending，依赖重算后下游槽位清空。
	if err := b.RevertMatch(1, 0); err != nil {
		t.Fatal(err)
	}
	m = b.Rounds[0][0]
	if m.Status != StatusPending || m.Winner != 0 || m.WalkLoser != 0 {
		t.Fatalf("撤回弃权后应回到未录入：%+v", m)
	}
	if b.Rounds[1][0].SlotA != 0 {
		t.Errorf("撤回弃权后下游槽位应清空，得到 %d", b.Rounds[1][0].SlotA)
	}
}

func TestCannotEditByeMatch(t *testing.T) {
	b, _ := New(makePlayers(13))
	err := b.EnterResult(Entry{Round: 1, Index: 0, ScoreA: 15, ScoreB: 0})
	if err == nil {
		t.Error("轮空自动场不能手工录入")
	}
	if err := b.RevertMatch(1, 0); err == nil {
		t.Error("轮空自动场不能撤销")
	}
}

func TestScoreValidation(t *testing.T) {
	b, _ := New(makePlayers(8))
	if err := b.EnterResult(Entry{Round: 1, Index: 0, ScoreA: 10, ScoreB: 10}); err == nil {
		t.Error("平局应被拒绝")
	}
	if err := b.EnterResult(Entry{Round: 1, Index: 0, ScoreA: -1, ScoreB: 5}); err == nil {
		t.Error("负比分应被拒绝")
	}
}

// buildCorrectionScenario 复现“上游误填、下游已开打”的场景。
func buildCorrectionScenario(t *testing.T) *Bracket {
	t.Helper()
	b, err := New(makePlayers(13))
	if err != nil {
		t.Fatal(err)
	}
	steps := []Entry{
		{Round: 1, Index: 7, ScoreA: 11, ScoreB: 15},
		{Round: 1, Index: 1, ScoreA: 13, ScoreB: 15}, // 误填：slotB(9) 胜
		{Round: 1, Index: 2, ScoreA: 15, ScoreB: 12},
		{Round: 1, Index: 3, ScoreA: 15, ScoreB: 11},
		{Round: 1, Index: 5, ScoreA: 15, ScoreB: 9},
		{Round: 2, Index: 0, ScoreA: 15, ScoreB: 10},
		{Round: 2, Index: 1, ScoreA: 14, ScoreB: 15},
		{Round: 2, Index: 2, ScoreA: 15, ScoreB: 9},
		{Round: 2, Index: 3, ScoreA: 10, ScoreB: 15},
		{Round: 3, Index: 1, ScoreA: 15, ScoreB: 13},
		{Round: 3, Index: 0, ScoreA: 15, ScoreB: 12},
	}
	for _, e := range steps {
		if err := b.EnterResult(e); err != nil {
			t.Fatalf("准备场景失败 r%dm%d: %v", e.Round, e.Index, err)
		}
	}
	return b
}

func TestBlockedRevisionListsAffectedMatches(t *testing.T) {
	b := buildCorrectionScenario(t)
	m := &b.Rounds[0][1]
	blocked := b.BlockedRevisions(m)
	if len(blocked) != 2 {
		t.Fatalf("应列出 2 场受影响对阵，得到 %d: %+v", len(blocked), blocked)
	}
	ids := map[string]bool{}
	for _, bm := range blocked {
		ids[bm.ID] = true
		if bm.Detail == "" {
			t.Errorf("阻塞项 %s 缺少明细", bm.ID)
		}
	}
	if !ids["r2m0"] || !ids["r3m0"] {
		t.Errorf("阻塞清单应为 r2m0、r3m0，得到 %v", ids)
	}

	// 直接提交改判必须被拒绝，且数据原样不动。
	before := b.Rounds[0][1]
	err := b.EnterResult(Entry{Round: 1, Index: 1, ScoreA: 15, ScoreB: 13})
	if !errors.Is(err, ErrBlocked) {
		t.Fatalf("改判应返回 ErrBlocked，得到 %v", err)
	}
	if b.Rounds[0][1].Winner != before.Winner || b.Rounds[0][1].ScoreA != 13 {
		t.Error("被阻塞的改判不得改动任何数据")
	}
}

func TestRevertOneByOneThenCorrect(t *testing.T) {
	b := buildCorrectionScenario(t)

	// 撤销一场后，阻塞清单缩短。
	if err := b.RevertMatch(3, 0); err != nil {
		t.Fatal(err)
	}
	if blocked := b.BlockedRevisions(&b.Rounds[0][1]); len(blocked) != 1 || blocked[0].ID != "r2m0" {
		t.Fatalf("撤销半决赛后应只剩 r2m0 阻塞，得到 %+v", blocked)
	}
	if err := b.RevertMatch(2, 0); err != nil {
		t.Fatal(err)
	}
	if blocked := b.BlockedRevisions(&b.Rounds[0][1]); len(blocked) != 0 {
		t.Fatalf("全部撤销后不应再有阻塞，得到 %+v", blocked)
	}

	// 改判可以提交，新选手进入下游而非顶替旧比分。
	if err := b.EnterResult(Entry{Round: 1, Index: 1, ScoreA: 15, ScoreB: 13}); err != nil {
		t.Fatalf("松开依赖后改判应成功: %v", err)
	}
	if b.Rounds[0][1].Winner != 8 {
		t.Errorf("r1m1 胜者应为 8 号，得到 %d", b.Rounds[0][1].Winner)
	}
	r2m0 := b.Rounds[1][0]
	if r2m0.SlotA != 1 || r2m0.SlotB != 8 || r2m0.Status != StatusPending {
		t.Errorf("r2m0 应为 1 vs 8 的未录入场，得到 %+v", r2m0)
	}

	// 另一半签表的半决赛确认成绩保持原样。
	other := b.Rounds[2][1]
	if other.Winner != 2 || other.Status != StatusFinished || other.ScoreA != 15 {
		t.Errorf("不受影响的 r3m1 应保持原样，得到 %+v", other)
	}
}

func TestSourcesTraceOrigin(t *testing.T) {
	b := buildCorrectionScenario(t)
	src, err := b.Sources(2, 0)
	if err != nil {
		t.Fatal(err)
	}
	if len(src) != 2 {
		t.Fatalf("应有两个来源，得到 %d", len(src))
	}
	if src[0].Kind != "bye" || src[0].Seed != 1 {
		t.Errorf("左槽位应来自 1 号轮空，得到 %+v", src[0])
	}
	if src[1].Kind != "win" || src[1].Seed != 9 {
		t.Errorf("右槽位应来自 9 号获胜，得到 %+v", src[1])
	}
	// 首轮来源是种子位说明。
	first, err := b.Sources(1, 0)
	if err != nil {
		t.Fatal(err)
	}
	if first[0].Kind != "seed" || first[1].Kind != "empty" {
		t.Errorf("首轮来源类型错误：%+v", first)
	}
}

func TestRevertPendingRejected(t *testing.T) {
	b, _ := New(makePlayers(8))
	if err := b.RevertMatch(1, 0); err == nil {
		t.Error("撤销未录入场应报错")
	}
}

func TestDeepCopyIsolation(t *testing.T) {
	b := buildCorrectionScenario(t)
	cp := b.DeepCopy()
	if err := cp.RevertMatch(3, 0); err != nil {
		t.Fatal(err)
	}
	if b.Rounds[2][0].Status != StatusFinished {
		t.Error("深拷贝上的撤销影响了原签表")
	}
}
