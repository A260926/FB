// Package bracket 实现单败淘汰签表的纯领域逻辑：
// 标准镜像种子位、最小二次幂签表、轮空自动晋级、双空位处理，
// 以及“上游纠错必须先逐场撤销下游成绩”的修订约束。
package bracket

import (
	"errors"
	"fmt"
	"sort"
)

// 对阵状态四态，弃权(walkover)与未录入(pending)是不同状态。
const (
	StatusPending  = "pending"  // 未录入：双方就位但尚无任何成绩
	StatusFinished = "finished" // 已录入比分并确认胜者
	StatusWalkover = "walkover" // 弃权：一方弃权，另一方晋级，无比分
	StatusBye      = "bye"      // 轮空：该场只有一名选手，系统自动推进
)

// Player 是一名选手。Seed 为唯一 1..N 种子序号，Name 为展示名。
type Player struct {
	Seed int    `json:"seed"`
	Name string `json:"name"`
}

// Match 是签表中的一场对阵。
type Match struct {
	ID      string `json:"id"`
	Round   int    `json:"round"`   // 1 为首轮，数字越大越靠后
	Index   int    `json:"index"`   // 该轮内从 0 开始的序号
	FedFrom []int  `json:"fedFrom"` // 两个来源对阵在“上一轮”中的 Index；首轮为空
	SlotA   int    `json:"slotA"`   // 左槽位种子号，0 表示空位
	SlotB   int    `json:"slotB"`   // 右槽位种子号，0 表示空位
	Status  string `json:"status"`  // pending/finished/walkover/bye
	ScoreA  int    `json:"scoreA"`  // 仅 finished 有意义
	ScoreB  int    `json:"scoreB"`  // 仅 finished 有意义
	Winner  int    `json:"winner"`  // 胜者种子号；bye/walkover/finished 已定时非 0
	// WalkLoser 为弃权方种子号；仅 walkover 有意义。
	WalkLoser int `json:"walkLoser,omitempty"`
	// Auto 为 true 表示轮空由系统自动生成，教练不能手工编辑。
	Auto bool `json:"auto,omitempty"`
}

// Bracket 是一份完整签表及其成绩。
type Bracket struct {
	Players     []Player  `json:"players"`
	Size        int       `json:"size"` // 签表容量（二次幂）
	TotalRounds int       `json:"totalRounds"`
	Rounds      [][]Match `json:"rounds"`
	playerMap   map[int]*Player
}

// mirrorSeed 按标准镜像规则计算位置 pos（1..size）上的种子序号。
// 每次容量翻倍时，在每个旧种子对面放入“补数种子”（2n+1-s），
// 生成例如 16 位签表的 1,16,8,9,4,13,5,12,2,15,7,10,3,14,6,11。
func mirrorSeed(pos, size int) int {
	seq := []int{1, 2}
	for len(seq) < size {
		n := len(seq)
		next := make([]int, 0, 2*n)
		for _, s := range seq {
			next = append(next, s, 2*n+1-s)
		}
		seq = next
	}
	return seq[pos-1]
}

// New 依据选手列表构建签表：取不小于人数的最小二次幂作为容量，
// 按标准镜像种子位安放选手，其余位置留空（轮空来源）。
func New(players []Player) (*Bracket, error) {
	n := len(players)
	if n < 8 || n > 32 {
		return nil, fmt.Errorf("选手人数须在 8 到 32 之间，当前为 %d", n)
	}
	seen := map[int]bool{}
	for _, p := range players {
		if p.Seed < 1 || p.Seed > n {
			return nil, fmt.Errorf("种子序号 %d 超出 1..%d 范围", p.Seed, n)
		}
		if seen[p.Seed] {
			return nil, fmt.Errorf("种子序号 %d 重复", p.Seed)
		}
		seen[p.Seed] = true
		if p.Name == "" {
			return nil, fmt.Errorf("种子 %d 缺少姓名", p.Seed)
		}
	}
	size := 8
	for size < n {
		size *= 2
	}
	totalRounds := 0
	for s := size; s > 1; s /= 2 {
		totalRounds++
	}

	b := &Bracket{
		Players:     append([]Player(nil), players...),
		Size:        size,
		TotalRounds: totalRounds,
		playerMap:   map[int]*Player{},
	}
	sort.Slice(b.Players, func(i, j int) bool { return b.Players[i].Seed < b.Players[j].Seed })
	for i := range b.Players {
		b.playerMap[b.Players[i].Seed] = &b.Players[i]
	}

	// 首轮：镜像位置上有人则放种子，否则为 0（空位）。
	first := make([]Match, size/2)
	for i := 0; i < size/2; i++ {
		first[i] = Match{
			ID:     matchID(1, i),
			Round:  1,
			Index:  i,
			SlotA:  occupiedSeed(b, mirrorSeed(2*i+1, size)),
			SlotB:  occupiedSeed(b, mirrorSeed(2*i+2, size)),
			Status: StatusPending,
		}
	}
	b.Rounds = [][]Match{first}
	for r := 2; r <= totalRounds; r++ {
		prev := b.Rounds[r-2]
		cur := make([]Match, len(prev)/2)
		for i := range cur {
			cur[i] = Match{
				ID:      matchID(r, i),
				Round:   r,
				Index:   i,
				FedFrom: []int{2 * i, 2*i + 1},
				Status:  StatusPending,
			}
		}
		b.Rounds = append(b.Rounds, cur)
	}
	b.Propagate()
	return b, nil
}

func occupiedSeed(b *Bracket, seed int) int {
	if _, ok := b.playerMap[seed]; ok {
		return seed
	}
	return 0
}

func matchID(round, index int) string {
	return fmt.Sprintf("r%dm%d", round, index)
}

// Find 返回指定轮、序号的对阵指针（指针在没有重建签表前稳定）。
func (b *Bracket) Find(round, index int) (*Match, error) {
	if round < 1 || round > len(b.Rounds) {
		return nil, fmt.Errorf("轮次 %d 不存在", round)
	}
	if index < 0 || index >= len(b.Rounds[round-1]) {
		return nil, fmt.Errorf("第 %d 轮没有序号 %d 的对阵", round, index)
	}
	return &b.Rounds[round-1][index], nil
}

// Propagate 依据每场已定的胜者向下一轮槽位推进，并自动处理轮空。
// 规则：
//   - 轮空：某场只有一名选手（另一个槽位为空），该选手自动晋级；
//   - 双空位：两个槽位都为空，不产生任何选手（槽位保持 0），
//     不会凭空生成胜者，其下游可能继续是双空位；
//   - 弃权/比分确认的胜者按结构推进；
//   - 当来源胜者变化导致下游槽位换人时，下游已有成绩会被保留在原记录上，
//     由修订流程（BlockedRevisions / RevertMatch）显式处理，本函数不静默覆写。
func (b *Bracket) Propagate() {
	for r := 1; r <= len(b.Rounds); r++ {
		for i := range b.Rounds[r-1] {
			m := &b.Rounds[r-1][i]
			b.applyAutoBye(m)
			if r == len(b.Rounds) {
				continue
			}
			next := &b.Rounds[r][i/2]
			target := &next.SlotA
			if i%2 == 1 {
				target = &next.SlotB
			}
			*target = m.Winner // 双空位时 Winner 为 0，槽位保持空
		}
	}
}

// applyAutoBye 依据当前槽位重算结构性轮空。
// 轮空是派生状态而非手工成绩：
//   - 仅一名选手（另一槽位为空）：自动轮空，该选手晋级；
//   - 双空位：不生成选手，保持 pending、Winner 为 0；
//   - 曾经轮空、后来槽位被上游成绩补齐：自动退出轮空，回到未录入；
//   - finished/walkover 等手工成绩不由结构重算，留给修订流程处理。
func (b *Bracket) applyAutoBye(m *Match) {
	single := (m.SlotA != 0) != (m.SlotB != 0)
	if m.Auto {
		if single {
			m.Status = StatusBye
			if m.SlotA != 0 {
				m.Winner = m.SlotA
			} else {
				m.Winner = m.SlotB
			}
			return
		}
		// 槽位已补齐（或被掏空），轮空结构前提消失。
		m.Auto = false
		m.Status = StatusPending
		m.Winner = 0
		return
	}
	if m.Status != StatusPending {
		return
	}
	if single {
		m.Auto = true
		m.Status = StatusBye
		if m.SlotA != 0 {
			m.Winner = m.SlotA
		} else {
			m.Winner = m.SlotB
		}
	}
	// 双方就位或双空位：保持 pending，胜者为 0。
}

// Entry 是一次成绩录入/修订指令。
type Entry struct {
	Round  int `json:"round"`
	Index  int `json:"index"`
	ScoreA int `json:"scoreA"`
	ScoreB int `json:"scoreB"`
	// Walkover 为 true 表示弃权录入，此时 LoserSeed 指明弃权方。
	Walkover  bool `json:"walkover"`
	LoserSeed int  `json:"loserSeed"`
}

var (
	// ErrBlocked 表示修订被下游已确认成绩阻塞，详情见 BlockedRevisions。
	ErrBlocked = errors.New("下游已有确认成绩，须先逐场撤销")
	// ErrDoubleEmpty 表示双空位对阵不能录入成绩。
	ErrDoubleEmpty = errors.New("双空位对阵没有选手，不能录入成绩")
)

// EnterResult 录入一场比分或弃权。轮空场为系统自动场，禁止手工编辑。
// 若该场胜者发生变化且下游已开打，返回 ErrBlocked 且不做任何修改。
func (b *Bracket) EnterResult(e Entry) error {
	m, err := b.Find(e.Round, e.Index)
	if err != nil {
		return err
	}
	if m.Auto {
		return fmt.Errorf("对阵 %s 为轮空自动晋级，不能手工录入", m.ID)
	}
	if m.SlotA == 0 && m.SlotB == 0 {
		return ErrDoubleEmpty
	}
	if m.SlotA == 0 || m.SlotB == 0 {
		return fmt.Errorf("对阵 %s 只有一名选手，应走轮空而非手工录入", m.ID)
	}

	newWinner, newStatus, walkLoser, err := b.evaluateEntry(m, e)
	if err != nil {
		return err
	}
	if m.Winner != 0 && newWinner != m.Winner {
		if blocked := b.BlockedRevisions(m); len(blocked) > 0 {
			return fmt.Errorf("%w：%s 的胜者将由 %d 改为 %d，受影响对阵 %d 场",
				ErrBlocked, m.ID, m.Winner, newWinner, len(blocked))
		}
	}

	m.Status = newStatus
	m.WalkLoser = walkLoser
	if newStatus == StatusWalkover {
		m.ScoreA, m.ScoreB = 0, 0
		m.Winner = newWinner
	} else {
		m.ScoreA, m.ScoreB = e.ScoreA, e.ScoreB
		m.Winner = newWinner
	}
	b.Propagate()
	return nil
}

func (b *Bracket) evaluateEntry(m *Match, e Entry) (winner int, status string, walkLoser int, err error) {
	if e.Walkover {
		if e.LoserSeed != m.SlotA && e.LoserSeed != m.SlotB {
			return 0, "", 0, fmt.Errorf("弃权方种子 %d 不在对阵 %s 中", e.LoserSeed, m.ID)
		}
		if e.LoserSeed == m.SlotA {
			return m.SlotB, StatusWalkover, m.SlotA, nil
		}
		return m.SlotA, StatusWalkover, m.SlotB, nil
	}
	if e.ScoreA == e.ScoreB {
		return 0, "", 0, fmt.Errorf("比分 %d:%d 平局，击剑比赛不允许平局", e.ScoreA, e.ScoreB)
	}
	if e.ScoreA < 0 || e.ScoreB < 0 {
		return 0, "", 0, errors.New("比分不能为负")
	}
	if e.ScoreA > e.ScoreB {
		return m.SlotA, StatusFinished, 0, nil
	}
	return m.SlotB, StatusFinished, 0, nil
}

// RevertMatch 撤销一场已确认成绩（finished/walkover），回到未录入状态。
// 轮空自动场不能撤销（其存在由签表结构决定）。撤销后重新计算全部推进，
// 下游槽位随之更新；若下游仍有成绩，其槽位与记录的不一致会通过
// BlockedRevisions / Consistent 暴露，由教练继续逐场撤销。
func (b *Bracket) RevertMatch(round, index int) error {
	m, err := b.Find(round, index)
	if err != nil {
		return err
	}
	if m.Auto {
		return fmt.Errorf("对阵 %s 为轮空自动晋级，不能撤销", m.ID)
	}
	if m.Status == StatusPending {
		return fmt.Errorf("对阵 %s 本就未录入", m.ID)
	}
	m.Status = StatusPending
	m.Winner = 0
	m.ScoreA, m.ScoreB = 0, 0
	m.WalkLoser = 0
	b.Propagate()
	return nil
}

// BlockedMatch 描述一场受上游修订影响、需要先撤销的下游对阵。
type BlockedMatch struct {
	ID     string `json:"id"`
	Round  int    `json:"round"`
	Index  int    `json:"index"`
	Status string `json:"status"`
	Winner int    `json:"winner"`
	Detail string `json:"detail"`
}

// BlockedRevisions 列出若修改 m 的胜者，必须先逐场撤销的全部下游对阵。
// 沿冠军路径向下：凡已有确认成绩（finished/walkover）的场次都要撤销；
// 轮空与双空位为结构自动结果，无需人工撤销（重算时自动重建）。
func (b *Bracket) BlockedRevisions(m *Match) []BlockedMatch {
	var out []BlockedMatch
	round, index := m.Round, m.Index
	for r := round + 1; r <= len(b.Rounds); r++ {
		index /= 2
		d := &b.Rounds[r-1][index]
		if d.Auto || d.Status == StatusPending {
			continue
		}
		out = append(out, BlockedMatch{
			ID: d.ID, Round: d.Round, Index: d.Index,
			Status: d.Status, Winner: d.Winner,
			Detail: b.blockDetail(d),
		})
	}
	return out
}

func (b *Bracket) blockDetail(d *Match) string {
	names := func(seed int) string {
		if seed == 0 {
			return "空位"
		}
		if p, ok := b.playerMap[seed]; ok {
			return fmt.Sprintf("%d号种子 %s", seed, p.Name)
		}
		return fmt.Sprintf("%d号种子", seed)
	}
	switch d.Status {
	case StatusFinished:
		return fmt.Sprintf("%s 对阵 %s，已录入比分 %d:%d，胜者 %s",
			names(d.SlotA), names(d.SlotB), d.ScoreA, d.ScoreB, names(d.Winner))
	case StatusWalkover:
		return fmt.Sprintf("%s 对阵 %s，%s 弃权，%s 晋级",
			names(d.SlotA), names(d.SlotB), names(d.WalkLoser), names(d.Winner))
	default:
		return d.Status
	}
}

// Source 描述一个对阵槽位的来源，用于页面“各轮来源”展示。
type Source struct {
	MatchID string `json:"matchId"`
	Round   int    `json:"round"`
	Index   int    `json:"index"`
	Seed    int    `json:"seed"`
	Name    string `json:"name"`
	Kind    string `json:"kind"` // seed 首轮种子 / bye 轮空晋级 / win 胜者晋级 / empty 空位
	Detail  string `json:"detail"`
}

// Sources 返回某场两个槽位各自的来源说明。
func (b *Bracket) Sources(round, index int) ([]Source, error) {
	m, err := b.Find(round, index)
	if err != nil {
		return nil, err
	}
	if round == 1 {
		return []Source{
			b.seedSource(m.SlotA, m.ID, 1, index),
			b.seedSource(m.SlotB, m.ID, 1, index),
		}, nil
	}
	prev := b.Rounds[round-2]
	la := prev[m.FedFrom[0]]
	lb := prev[m.FedFrom[1]]
	return []Source{b.winSource(&la), b.winSource(&lb)}, nil
}

func (b *Bracket) seedSource(seed int, id string, round, index int) Source {
	s := Source{MatchID: id, Round: round, Index: index, Seed: seed}
	if seed == 0 {
		s.Kind = "empty"
		s.Detail = "签表空位"
		return s
	}
	p := b.playerMap[seed]
	s.Name = p.Name
	s.Kind = "seed"
	s.Detail = fmt.Sprintf("首轮种子位：%d号种子 %s", seed, p.Name)
	return s
}

func (b *Bracket) winSource(m *Match) Source {
	s := Source{MatchID: m.ID, Round: m.Round, Index: m.Index, Seed: m.Winner}
	switch m.Status {
	case StatusBye:
		p := b.playerMap[m.Winner]
		s.Name = p.Name
		s.Kind = "bye"
		s.Detail = fmt.Sprintf("轮空自动晋级：%s（对手槽位为空）", p.Name)
	case StatusFinished:
		p := b.playerMap[m.Winner]
		s.Name = p.Name
		s.Kind = "win"
		s.Detail = fmt.Sprintf("%s 以 %d:%d 获胜晋级", p.Name, m.ScoreA, m.ScoreB)
	case StatusWalkover:
		p := b.playerMap[m.Winner]
		l := b.playerMap[m.WalkLoser]
		s.Name = p.Name
		s.Kind = "win"
		s.Detail = fmt.Sprintf("%s 因 %s 弃权晋级", p.Name, l.Name)
	default:
		if m.Winner == 0 {
			s.Kind = "empty"
			s.Detail = "上游双空位，未产生选手"
		} else {
			s.Kind = "empty"
			s.Detail = "上游尚未确认胜者"
		}
	}
	return s
}

// Inconsistency 描述一个槽位选手与其来源场记录胜者不一致的对阵，
// 用于修订预览：提示哪些已录入成绩已脱离当前结构。
type Inconsistency struct {
	MatchID string `json:"matchId"`
	Round   int    `json:"round"`
	Index   int    `json:"index"`
	Detail  string `json:"detail"`
}

// Consistent 检查所有非 pending 场次的胜者是否仍是当前槽位中的选手。
func (b *Bracket) Consistent() []Inconsistency {
	var out []Inconsistency
	for r := range b.Rounds {
		for i := range b.Rounds[r] {
			m := &b.Rounds[r][i]
			if m.Status == StatusPending || m.Auto {
				continue
			}
			if m.Winner != m.SlotA && m.Winner != m.SlotB {
				out = append(out, Inconsistency{
					MatchID: m.ID, Round: m.Round, Index: m.Index,
					Detail: fmt.Sprintf("记录胜者 %d 已不在当前对阵槽位中，须撤销重录", m.Winner),
				})
			}
		}
	}
	return out
}

// EvaluateForTest 导出录入校验规则，供应用层在副本上做试算判定，
// 不修改对阵本身。
func (b *Bracket) EvaluateForTest(m *Match, e Entry) (winner int, status string, walkLoser int, err error) {
	return b.evaluateEntry(m, e)
}

// DeepCopy 返回与原签表完全隔离的深拷贝，供预览试算使用。
func (b *Bracket) DeepCopy() *Bracket {
	cp := &Bracket{
		Size:        b.Size,
		TotalRounds: b.TotalRounds,
		playerMap:   map[int]*Player{},
	}
	cp.Players = append([]Player(nil), b.Players...)
	for i := range cp.Players {
		cp.playerMap[cp.Players[i].Seed] = &cp.Players[i]
	}
	cp.Rounds = make([][]Match, len(b.Rounds))
	for r := range b.Rounds {
		cp.Rounds[r] = make([]Match, len(b.Rounds[r]))
		for i := range b.Rounds[r] {
			m := b.Rounds[r][i]
			if m.FedFrom != nil {
				m.FedFrom = append([]int(nil), m.FedFrom...)
			}
			cp.Rounds[r][i] = m
		}
	}
	return cp
}

// PlayerName 供外部展示使用。
func (b *Bracket) PlayerName(seed int) string {
	if p, ok := b.playerMap[seed]; ok {
		return p.Name
	}
	return ""
}

// Snapshot 是发给页面前的只读视图。
type Snapshot struct {
	Players       []Player        `json:"players"`
	Size          int             `json:"size"`
	TotalRounds   int             `json:"totalRounds"`
	Rounds        [][]Match       `json:"rounds"`
	Inconsistency []Inconsistency `json:"inconsistency,omitempty"`
}

// View 生成带一致性检查的快照。
func (b *Bracket) View() Snapshot {
	return Snapshot{
		Players:       b.Players,
		Size:          b.Size,
		TotalRounds:   b.TotalRounds,
		Rounds:        b.Rounds,
		Inconsistency: b.Consistent(),
	}
}
