// Package exam implements the domain core of the oral-exam follow-up console:
// the question graph, the session/evidence ledger, equivalence dedup,
// branch rollback with shared-source retention and the actual-time budget
// planner. It uses only the Go standard library.
package exam

import (
	"crypto/rand"
	"encoding/hex"
	"errors"
	"fmt"
	"time"
)

// Competency is a capability point a card can provide evidence for.
type Competency struct {
	ID   string `json:"id"`
	Name string `json:"name"`
	Desc string `json:"desc,omitempty"`
}

// Edge is a branch from one card to a follow-up card.
type Edge struct {
	To    string `json:"to"`
	Label string `json:"label"`
}

// Card is a question card. Card.Covers lists the competency points the
// answer to this card may give evidence for (one answer may cover two).
// Cards sharing EquivGroup are equivalent follow-ups: they probe the same
// capability at the same depth and must never double-count coverage.
type Card struct {
	ID         string   `json:"id"`
	Code       string   `json:"code,omitempty"`
	Title      string   `json:"title"`
	Stem       string   `json:"stem"`
	Hint       string   `json:"hint,omitempty"`
	EstSec     int      `json:"estSec"`
	Covers     []string `json:"covers"`
	EquivGroup string   `json:"equivGroup,omitempty"`
	Edges      []Edge   `json:"edges"`
}

// Graph is the editable question graph plus the competency catalogue.
type Graph struct {
	ID                 string       `json:"id"`
	Title              string       `json:"title"`
	Root               string       `json:"root"`
	SuggestedBudgetSec int          `json:"suggestedBudgetSec"`
	Competencies       []Competency `json:"competencies"`
	Cards              []Card       `json:"cards"`
}

// CardMap indexes cards by ID.
func (g *Graph) CardMap() map[string]*Card {
	m := make(map[string]*Card, len(g.Cards))
	for i := range g.Cards {
		m[g.Cards[i].ID] = &g.Cards[i]
	}
	return m
}

// CompMap indexes competencies by ID.
func (g *Graph) CompMap() map[string]*Competency {
	m := make(map[string]*Competency, len(g.Competencies))
	for i := range g.Competencies {
		m[g.Competencies[i].ID] = &g.Competencies[i]
	}
	return m
}

// Card returns the card with the given ID.
func (g *Graph) Card(id string) (*Card, bool) {
	for i := range g.Cards {
		if g.Cards[i].ID == id {
			return &g.Cards[i], true
		}
	}
	return nil, false
}

// Validate checks structural integrity of an edited graph.
func (g *Graph) Validate() error {
	var errs []string
	if g.Root == "" {
		errs = append(errs, "缺少 root 起始卡")
	}
	if len(g.Cards) == 0 {
		errs = append(errs, "至少需要一张问题卡")
	}
	compIDs := map[string]bool{}
	for _, c := range g.Competencies {
		if c.ID == "" {
			errs = append(errs, "能力点存在空 id")
			continue
		}
		if compIDs[c.ID] {
			errs = append(errs, "能力点 id 重复: "+c.ID)
		}
		compIDs[c.ID] = true
	}
	// First pass: register every card id so edge targets can be resolved
	// regardless of card ordering in the JSON.
	cardIDs := map[string]bool{}
	for _, c := range g.Cards {
		if c.ID == "" {
			errs = append(errs, "存在空卡片 id")
			continue
		}
		if cardIDs[c.ID] {
			errs = append(errs, "卡片 id 重复: "+c.ID)
		}
		cardIDs[c.ID] = true
	}
	// Second pass: per-card field and edge validation.
	for _, c := range g.Cards {
		if c.ID == "" {
			continue
		}
		if c.Title == "" {
			errs = append(errs, fmt.Sprintf("卡片 %s 缺少标题", c.ID))
		}
		if c.Stem == "" {
			errs = append(errs, fmt.Sprintf("卡片 %s 缺少题面", c.ID))
		}
		if c.EstSec < 0 {
			errs = append(errs, fmt.Sprintf("卡片 %s 预计耗时不能为负", c.ID))
		}
		if len(c.Covers) == 0 {
			errs = append(errs, fmt.Sprintf("卡片 %s 至少关联一个能力点", c.ID))
		}
		for _, cp := range c.Covers {
			if !compIDs[cp] {
				errs = append(errs, fmt.Sprintf("卡片 %s 关联了不存在的能力点: %s", c.ID, cp))
			}
		}
		seenEdge := map[string]bool{}
		for _, e := range c.Edges {
			if e.To == "" {
				errs = append(errs, fmt.Sprintf("卡片 %s 存在空目标分支", c.ID))
				continue
			}
			if e.To == c.ID {
				errs = append(errs, fmt.Sprintf("卡片 %s 的分支不能指向自身", c.ID))
			}
			if !cardIDs[e.To] {
				errs = append(errs, fmt.Sprintf("卡片 %s 的分支指向不存在的卡: %s", c.ID, e.To))
			}
			key := e.To + "|" + e.Label
			if seenEdge[key] {
				errs = append(errs, fmt.Sprintf("卡片 %s 存在重复分支: %s", c.ID, e.To))
			}
			seenEdge[key] = true
		}
	}
	if g.Root != "" && !cardIDs[g.Root] {
		errs = append(errs, "root 指向不存在的卡片: "+g.Root)
	}
	// Every card must be reachable from the root so the demo graph is navigable.
	if g.Root != "" && cardIDs[g.Root] {
		reachable := map[string]bool{g.Root: true}
		queue := []string{g.Root}
		for len(queue) > 0 {
			id := queue[0]
			queue = queue[1:]
			c, ok := g.Card(id)
			if !ok {
				continue
			}
			for _, e := range c.Edges {
				if !reachable[e.To] && cardIDs[e.To] {
					reachable[e.To] = true
					queue = append(queue, e.To)
				}
			}
		}
		for _, c := range g.Cards {
			if !reachable[c.ID] {
				errs = append(errs, fmt.Sprintf("卡片 %s 无法从起始卡 %s 到达", c.ID, g.Root))
			}
		}
	}
	if len(errs) > 0 {
		return errors.New(joinLines(errs))
	}
	return nil
}

func joinLines(items []string) string {
	out := ""
	for i, s := range items {
		if i > 0 {
			out += "\n"
		}
		out += "- " + s
	}
	return out
}

// Evidence is one confirmed capability source. Records are never deleted:
// rollback marks them inactive so replay keeps the full round history.
type Evidence struct {
	ID             string    `json:"id"`
	RoundID        string    `json:"roundId"`
	CardID         string    `json:"cardId"`
	CompID         string    `json:"compId"`
	Note           string    `json:"note,omitempty"`
	EquivDuplicate bool      `json:"equivDuplicate,omitempty"`
	Active         bool      `json:"active"`
	Seq            int       `json:"seq"`
	CreatedAt      time.Time `json:"createdAt"`
}

// Round is one encounter with a card (one 回合), including abandoned ones.
type Round struct {
	ID          string    `json:"id"`
	Seq         int       `json:"seq"`
	CardID      string    `json:"cardId"`
	BranchLabel string    `json:"branchLabel,omitempty"`
	EnteredAt   time.Time `json:"enteredAt"`
	ActualSec   int       `json:"actualSec"`
	EvidenceIDs []string  `json:"evidenceIds"`
	Status      string    `json:"status"` // active | done | abandoned
}

// Event is an audit-log entry for replay and debugging.
type Event struct {
	Seq  int            `json:"seq"`
	At   time.Time      `json:"at"`
	Type string         `json:"type"`
	Data map[string]any `json:"data,omitempty"`
}

// Session is one live examination session. The graph is snapshotted into
// the session so editing the graph later never mutates a saved session.
type Session struct {
	ID             string      `json:"id"`
	Candidate      string      `json:"candidate"`
	BudgetSec      int         `json:"budgetSec"`
	CreatedAt      time.Time   `json:"createdAt"`
	UpdatedAt      time.Time   `json:"updatedAt"`
	Graph          Graph       `json:"graph"`
	CurrentRoundID string      `json:"currentRoundId"`
	Trail          []string    `json:"trail"` // round IDs from root round to the current round
	Rounds         []*Round    `json:"rounds"`
	Evidence       []*Evidence `json:"evidence"`
	Events         []Event     `json:"events"`
	Counter        int         `json:"counter"`
}

func now() time.Time { return time.Now().UTC() }

func newID(prefix string) string {
	b := make([]byte, 6)
	_, _ = rand.Read(b)
	return prefix + "-" + hex.EncodeToString(b)
}

func (s *Session) nextSeq() int {
	s.Counter++
	return s.Counter
}

func (s *Session) log(typ string, data map[string]any) {
	s.Events = append(s.Events, Event{Seq: s.nextSeq(), At: now(), Type: typ, Data: data})
	s.UpdatedAt = now()
}

// CurrentRound returns the round at the tip of the active trail.
func (s *Session) CurrentRound() *Round {
	if len(s.Trail) == 0 {
		return nil
	}
	id := s.Trail[len(s.Trail)-1]
	for _, r := range s.Rounds {
		if r.ID == id {
			return r
		}
	}
	return nil
}

// CurrentCard returns the card shown on the big screen / console now.
func (s *Session) CurrentCard() (*Card, bool) {
	r := s.CurrentRound()
	if r == nil {
		return nil, false
	}
	return s.Graph.Card(r.CardID)
}

// RoundByID finds a round.
func (s *Session) RoundByID(id string) *Round {
	for _, r := range s.Rounds {
		if r.ID == id {
			return r
		}
	}
	return nil
}

// ActiveEvidence returns evidence still counting toward coverage.
func (s *Session) ActiveEvidence() []*Evidence {
	out := make([]*Evidence, 0, len(s.Evidence))
	for _, e := range s.Evidence {
		if e.Active {
			out = append(out, e)
		}
	}
	return out
}

// NewSession creates a session and enters the graph root card.
func NewSession(g Graph, candidate string, budgetSec int) (*Session, error) {
	if err := g.Validate(); err != nil {
		return nil, fmt.Errorf("问题图校验失败: %w", err)
	}
	if budgetSec <= 0 {
		budgetSec = g.SuggestedBudgetSec
	}
	if budgetSec <= 0 {
		budgetSec = 1200
	}
	if candidate == "" {
		candidate = "未命名学员"
	}
	t := now()
	s := &Session{
		ID:        newID("sess"),
		Candidate: candidate,
		BudgetSec: budgetSec,
		CreatedAt: t,
		UpdatedAt: t,
		Graph:     g,
	}
	s.log("create", map[string]any{
		"candidate":  candidate,
		"budgetSec":  budgetSec,
		"graphId":    g.ID,
		"graphTitle": g.Title,
		"cardCount":  len(g.Cards),
	})
	s.enterCard(g.Root, "")
	s.log("start", map[string]any{"cardId": g.Root})
	return s, nil
}

func (s *Session) enterCard(cardID, branchLabel string) *Round {
	r := &Round{
		ID:          newID("r"),
		Seq:         len(s.Rounds) + 1,
		CardID:      cardID,
		BranchLabel: branchLabel,
		EnteredAt:   now(),
		Status:      "active",
	}
	s.Rounds = append(s.Rounds, r)
	s.Trail = append(s.Trail, r.ID)
	s.CurrentRoundID = r.ID
	s.UpdatedAt = now()
	return r
}

// RecordActual sets the actual elapsed seconds for the current card
// (the stopwatch reading or an instructor correction).
func (s *Session) RecordActual(sec int) error {
	r := s.CurrentRound()
	if r == nil {
		return errors.New("当前没有进行中的问题卡")
	}
	if sec < 0 {
		return errors.New("实际用时不能为负")
	}
	r.ActualSec = sec
	s.UpdatedAt = now()
	return nil
}

// Advance finalises the current card (actualSec >= 0 sets its actual time)
// and follows the edge to toCardID. The budget never blocks advancement:
// over-budget continuation is an explicit, visible state, not an error.
func (s *Session) Advance(toCardID string, actualSec int) error {
	cur := s.CurrentRound()
	if cur == nil {
		return errors.New("当前没有进行中的问题卡")
	}
	curCard, ok := s.Graph.Card(cur.CardID)
	if !ok {
		return fmt.Errorf("当前卡 %s 不在图中", cur.CardID)
	}
	var edge *Edge
	for i := range curCard.Edges {
		if curCard.Edges[i].To == toCardID {
			edge = &curCard.Edges[i]
			break
		}
	}
	if edge == nil {
		return fmt.Errorf("卡 %s 没有指向 %s 的分支", cur.CardID, toCardID)
	}
	if actualSec >= 0 {
		cur.ActualSec = actualSec
	}
	cur.Status = "done"
	s.enterCard(toCardID, edge.Label)
	s.log("advance", map[string]any{
		"from":      cur.CardID,
		"to":        toCardID,
		"label":     edge.Label,
		"actualSec": cur.ActualSec,
	})
	return nil
}
