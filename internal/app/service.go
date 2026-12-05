// Package app 把签表领域逻辑包装成可被 HTTP 层调用的应用服务，
// 包含内存存储、修订预览（不落库的试算）与演示剧本。
package app

import (
	"errors"
	"fmt"
	"sync"

	"fencing-camp/internal/bracket"
)

// Service 管理多份签表的内存存储。所有写操作串行化，
// 预览（dry-run）在副本上试算，绝不改动已确认数据。
type Service struct {
	mu       sync.Mutex
	brackets map[string]*bracket.Bracket
}

func New() *Service {
	return &Service{brackets: map[string]*bracket.Bracket{}}
}

// Create 新建一份签表。
func (s *Service) Create(id string, players []bracket.Player) (*bracket.Bracket, error) {
	b, err := bracket.New(players)
	if err != nil {
		return nil, err
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if _, exists := s.brackets[id]; exists {
		return nil, fmt.Errorf("签表 %s 已存在", id)
	}
	s.brackets[id] = b
	return clone(b), nil
}

// Get 返回签表快照副本。
func (s *Service) Get(id string) (*bracket.Bracket, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	b, ok := s.brackets[id]
	if !ok {
		return nil, ErrNotFound
	}
	return clone(b), nil
}

// ErrNotFound 表示签表不存在。
var ErrNotFound = errors.New("签表不存在")

// Preview 是一次修订试算结果：原状态、拟议状态、受影响对阵与阻塞信息。
type Preview struct {
	Allowed        bool                   `json:"allowed"`
	Reason         string                 `json:"reason,omitempty"`
	Before         bracket.Snapshot       `json:"before"`
	After          *bracket.Snapshot      `json:"after,omitempty"`
	Blocked        []bracket.BlockedMatch `json:"blocked,omitempty"`
	RequestedEntry bracket.Entry          `json:"requestedEntry"`
}

// PreviewEntry 在副本上试算录入，不修改真实签表。
// 当胜者变化且下游已确认时，返回阻塞清单而不是试算结果。
func (s *Service) PreviewEntry(id string, e bracket.Entry) (Preview, error) {
	s.mu.Lock()
	b, ok := s.brackets[id]
	s.mu.Unlock()
	if !ok {
		return Preview{}, ErrNotFound
	}
	work := clone(b)
	m, err := work.Find(e.Round, e.Index)
	if err != nil {
		return Preview{}, err
	}
	p := Preview{Before: b.View(), RequestedEntry: e}

	newWinner, _, _, err := func() (int, string, int, error) {
		dummy := bracket.Match{SlotA: m.SlotA, SlotB: m.SlotB, ID: m.ID}
		return evaluate(work, &dummy, e)
	}()
	if err != nil {
		p.Allowed = false
		p.Reason = err.Error()
		return p, nil
	}
	if m.Winner != 0 && newWinner != m.Winner {
		if blocked := work.BlockedRevisions(m); len(blocked) > 0 {
			p.Allowed = false
			p.Blocked = blocked
			p.Reason = fmt.Sprintf("胜者将由 %d 号改为 %d 号，须先逐场撤销 %d 场下游成绩",
				m.Winner, newWinner, len(blocked))
			return p, nil
		}
	}
	if err := work.EnterResult(e); err != nil {
		p.Allowed = false
		p.Reason = err.Error()
		return p, nil
	}
	view := work.View()
	p.After = &view
	p.Allowed = true
	return p, nil
}

// SubmitEntry 在预览通过后正式提交录入。
func (s *Service) SubmitEntry(id string, e bracket.Entry) (*bracket.Bracket, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	b, ok := s.brackets[id]
	if !ok {
		return nil, ErrNotFound
	}
	if err := b.EnterResult(e); err != nil {
		return nil, err
	}
	return clone(b), nil
}

// Revert 撤销一场成绩并重新计算依赖推进。
func (s *Service) Revert(id string, round, index int) (*bracket.Bracket, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	b, ok := s.brackets[id]
	if !ok {
		return nil, ErrNotFound
	}
	if err := b.RevertMatch(round, index); err != nil {
		return nil, err
	}
	return clone(b), nil
}

// Replace 用另一个服务的全部数据替换当前数据，用于演示重置。
func (s *Service) Replace(other *Service) {
	s.mu.Lock()
	defer s.mu.Unlock()
	other.mu.Lock()
	defer other.mu.Unlock()
	s.brackets = other.brackets
}

// Sources 返回某场两个槽位的来源说明。
func (s *Service) Sources(id string, round, index int) ([]bracket.Source, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	b, ok := s.brackets[id]
	if !ok {
		return nil, ErrNotFound
	}
	return b.Sources(round, index)
}

// evaluate 复用领域包的校验规则做试算判定。
func evaluate(b *bracket.Bracket, m *bracket.Match, e bracket.Entry) (int, string, int, error) {
	return b.EvaluateForTest(m, e)
}

func clone(b *bracket.Bracket) *bracket.Bracket {
	// 序列化反序列化成本低、且能保证副本与真实数据完全隔离。
	return b.DeepCopy()
}
