package exam

import (
	"errors"
	"fmt"
	"sort"
)

// EquivDup describes one recorded evidence that is a duplicate of an
// equivalent follow-up already confirmed. The source is kept (it is still a
// real confirmed answer) but it adds no new coverage count.
type EquivDup struct {
	CompID       string `json:"compId"`
	CompName     string `json:"compName"`
	CardID       string `json:"cardId"`
	EquivGroup   string `json:"equivGroup"`
	PartnerCard  string `json:"partnerCardId"`
	PartnerRound string `json:"partnerRoundId"`
}

// EvidenceReport is the result of recording evidence on the current card.
type EvidenceReport struct {
	Recorded        []*Evidence    `json:"recorded"`
	AddedComps      []string       `json:"addedComps"`
	AddedCompNames  []string       `json:"addedCompNames"`
	EquivDuplicates []EquivDup     `json:"equivDuplicates"`
	AlreadyCovered  []CoverageItem `json:"alreadyCovered"`
}

// AddEvidence records that the current answer demonstrated the given
// competency points. Every comp must be one the card can cover; one call may
// carry two comps (one answer -> two capability points).
func (s *Session) AddEvidence(compIDs []string, note string) (*EvidenceReport, error) {
	r := s.CurrentRound()
	if r == nil {
		return nil, errors.New("当前没有进行中的问题卡")
	}
	card, ok := s.Graph.Card(r.CardID)
	if !ok {
		return nil, fmt.Errorf("当前卡 %s 不在图中", r.CardID)
	}
	coverSet := map[string]bool{}
	for _, c := range card.Covers {
		coverSet[c] = true
	}
	// Deduplicate the requested comps while preserving order.
	req := []string{}
	seenReq := map[string]bool{}
	for _, c := range compIDs {
		if c == "" || seenReq[c] {
			continue
		}
		seenReq[c] = true
		if !coverSet[c] {
			return nil, fmt.Errorf("卡 %s 不能为能力点 %s 提供证据", card.ID, c)
		}
		req = append(req, c)
	}
	if len(req) == 0 {
		return nil, errors.New("请至少选择一个已出现的能力点")
	}
	// One evidence record per (round, comp): the instructor confirms each
	// capability once per card encounter.
	for _, cid := range req {
		for _, e := range s.Evidence {
			if e.RoundID == r.ID && e.CompID == cid {
				return nil, fmt.Errorf("本卡已记录能力点 %s 的证据，请勿重复登记", cid)
			}
		}
	}

	before := s.CoverageReport(-1)
	beforeCovered := map[string]bool{}
	for _, item := range before.Items {
		if item.Covered {
			beforeCovered[item.Comp.ID] = true
		}
	}

	rep := &EvidenceReport{}
	for _, cid := range req {
		ev := &Evidence{
			ID:        newID("ev"),
			RoundID:   r.ID,
			CardID:    card.ID,
			CompID:    cid,
			Note:      note,
			Active:    true,
			Seq:       s.nextSeq(),
			CreatedAt: now(),
		}
		// Equivalence dedup flag: an active source for the same comp from
		// another card in the same EquivGroup means this follow-up is
		// equivalent and does not add coverage.
		if card.EquivGroup != "" {
			for _, old := range s.ActiveEvidence() {
				if old.CompID != cid || old.RoundID == r.ID {
					continue
				}
				oldCard, ok := s.Graph.Card(old.CardID)
				if ok && oldCard.EquivGroup == card.EquivGroup {
					ev.EquivDuplicate = true
					comp := s.Graph.CompMap()[cid]
					name := cid
					if comp != nil {
						name = comp.Name
					}
					rep.EquivDuplicates = append(rep.EquivDuplicates, EquivDup{
						CompID:       cid,
						CompName:     name,
						CardID:       card.ID,
						EquivGroup:   card.EquivGroup,
						PartnerCard:  old.CardID,
						PartnerRound: old.RoundID,
					})
					break
				}
			}
		}
		s.Evidence = append(s.Evidence, ev)
		r.EvidenceIDs = append(r.EvidenceIDs, ev.ID)
		rep.Recorded = append(rep.Recorded, ev)
		if !beforeCovered[cid] {
			rep.AddedComps = append(rep.AddedComps, cid)
			if comp, ok := s.Graph.CompMap()[cid]; ok {
				rep.AddedCompNames = append(rep.AddedCompNames, comp.Name)
			}
		}
	}
	s.log("evidence", map[string]any{
		"roundId":         r.ID,
		"cardId":          card.ID,
		"compIds":         req,
		"addedComps":      rep.AddedComps,
		"equivDuplicates": len(rep.EquivDuplicates),
	})
	after := s.CoverageReport(-1)
	// Report comps that were already covered before this submission.
	for _, cid := range req {
		if beforeCovered[cid] {
			for _, item := range after.Items {
				if item.Comp.ID == cid {
					rep.AlreadyCovered = append(rep.AlreadyCovered, item)
					break
				}
			}
		}
	}
	return rep, nil
}

// EvidenceSource is one active confirmation of a competency.
type EvidenceSource struct {
	EvidenceID     string `json:"evidenceId"`
	RoundID        string `json:"roundId"`
	CardID         string `json:"cardId"`
	CardTitle      string `json:"cardTitle"`
	EquivGroup     string `json:"equivGroup,omitempty"`
	EquivDuplicate bool   `json:"equivDuplicate"`
	Note           string `json:"note,omitempty"`
	At             string `json:"at"`
}

// CoverageItem is one competency point with its active sources.
type CoverageItem struct {
	Comp    Competency       `json:"comp"`
	Covered bool             `json:"covered"`
	Count   int              `json:"count"`
	Sources []EvidenceSource `json:"sources"`
}

// CoverageReport is the distinct-competency coverage ledger. Coverage is a
// set of competency IDs: equivalent follow-ups and repeated deep probes can
// add sources but never inflate the covered count.
type CoverageReport struct {
	Items        []CoverageItem  `json:"items"`
	CoveredCount int             `json:"coveredCount"`
	TotalCount   int             `json:"totalCount"`
	CoveredSet   map[string]bool `json:"-"`
}

// CoverageReport builds the coverage view. liveSec is unused here but kept
// for API symmetry; coverage depends only on active evidence.
func (s *Session) CoverageReport(_ int) CoverageReport {
	byComp := map[string][]*Evidence{}
	for _, e := range s.Evidence {
		if e.Active {
			byComp[e.CompID] = append(byComp[e.CompID], e)
		}
	}
	rep := CoverageReport{TotalCount: len(s.Graph.Competencies), CoveredSet: map[string]bool{}}
	for _, c := range s.Graph.Competencies {
		item := CoverageItem{Comp: c, Sources: []EvidenceSource{}}
		for _, e := range byComp[c.ID] {
			card, _ := s.Graph.Card(e.CardID)
			src := EvidenceSource{
				EvidenceID:     e.ID,
				RoundID:        e.RoundID,
				CardID:         e.CardID,
				EquivDuplicate: e.EquivDuplicate,
				Note:           e.Note,
				At:             e.CreatedAt.Format("15:04:05"),
			}
			if card != nil {
				src.CardTitle = card.Title
				src.EquivGroup = card.EquivGroup
			}
			item.Sources = append(item.Sources, src)
		}
		sort.SliceStable(item.Sources, func(i, j int) bool {
			return item.Sources[i].At < item.Sources[j].At
		})
		item.Count = len(item.Sources)
		item.Covered = item.Count > 0
		if item.Covered {
			rep.CoveredCount++
			rep.CoveredSet[c.ID] = true
		}
		rep.Items = append(rep.Items, item)
	}
	return rep
}

// BacktrackReport explains what a rollback changed.
type BacktrackReport struct {
	TargetRoundID   string         `json:"targetRoundId"`
	TargetCardID    string         `json:"targetCardId"`
	AbandonedRounds []string       `json:"abandonedRoundIds"`
	AbandonedCards  []string       `json:"abandonedCardIds"`
	Withdrawn       []*Evidence    `json:"withdrawn"`
	RemovedCompIDs  []string       `json:"removedCompIds"`  // comps with no active source left
	KeptSharedComps []string       `json:"keptSharedComps"` // comps still covered via another source
	CoverageAfter   CoverageReport `json:"coverageAfter"`
}

// Backtrack returns to a round on the active trail (by round ID, or by the
// latest trail round carrying cardID). Every round after the target is
// abandoned: its evidence is deactivated (withdrawn from coverage). Evidence
// whose competency still has an active source on a retained round survives —
// only evidence unique to the abandoned path is withdrawn.
func (s *Session) Backtrack(toRoundID, toCardID string, currentActualSec int) (*BacktrackReport, error) {
	if currentActualSec >= 0 {
		if cur := s.CurrentRound(); cur != nil {
			cur.ActualSec = currentActualSec
		}
	}
	targetIdx := -1
	if toRoundID != "" {
		for i, id := range s.Trail {
			if id == toRoundID {
				targetIdx = i
				break
			}
		}
		if targetIdx < 0 {
			return nil, fmt.Errorf("退回目标回合 %s 不在当前路径上", toRoundID)
		}
	} else if toCardID != "" {
		for i := len(s.Trail) - 1; i >= 0; i-- {
			r := s.RoundByID(s.Trail[i])
			if r != nil && r.CardID == toCardID {
				targetIdx = i
				break
			}
		}
		if targetIdx < 0 {
			return nil, fmt.Errorf("退回目标卡 %s 不在当前路径上", toCardID)
		}
	} else {
		return nil, errors.New("必须指定退回目标")
	}

	targetRound := s.RoundByID(s.Trail[targetIdx])
	abandonedIDs := append([]string{}, s.Trail[targetIdx+1:]...)
	abandonedSet := map[string]bool{}
	for _, id := range abandonedIDs {
		abandonedSet[id] = true
	}

	before := s.CoverageReport(-1)
	beforeSources := map[string]int{}
	for _, item := range before.Items {
		beforeSources[item.Comp.ID] = item.Count
	}

	br := &BacktrackReport{
		TargetRoundID:   targetRound.ID,
		TargetCardID:    targetRound.CardID,
		AbandonedRounds: abandonedIDs,
		Withdrawn:       []*Evidence{},
	}
	abandonedCards := []string{}
	for _, rid := range abandonedIDs {
		r := s.RoundByID(rid)
		if r == nil {
			continue
		}
		r.Status = "abandoned"
		abandonedCards = append(abandonedCards, r.CardID)
	}
	br.AbandonedCards = abandonedCards

	// Withdraw only evidence sourced from abandoned rounds.
	for _, e := range s.Evidence {
		if e.Active && abandonedSet[e.RoundID] {
			e.Active = false
			br.Withdrawn = append(br.Withdrawn, e)
		}
	}

	s.Trail = append([]string{}, s.Trail[:targetIdx+1]...)
	s.CurrentRoundID = targetRound.ID

	after := s.CoverageReport(-1)
	br.CoverageAfter = after
	for _, item := range after.Items {
		if beforeSources[item.Comp.ID] > 0 && !item.Covered {
			br.RemovedCompIDs = append(br.RemovedCompIDs, item.Comp.ID)
		}
		// Was touched by withdrawn evidence but still covered -> another
		// confirmed source on a retained round keeps it.
		touched := false
		for _, w := range br.Withdrawn {
			if w.CompID == item.Comp.ID {
				touched = true
				break
			}
		}
		if touched && item.Covered {
			br.KeptSharedComps = append(br.KeptSharedComps, item.Comp.ID)
		}
	}
	s.log("backtrack", map[string]any{
		"targetCardId":    br.TargetCardID,
		"abandonedRounds": len(abandonedIDs),
		"withdrawn":       len(br.Withdrawn),
		"removedComps":    br.RemovedCompIDs,
		"keptSharedComps": br.KeptSharedComps,
	})
	return br, nil
}

// UsedSec is the real elapsed time: every encounter's recorded actual time
// counts (including abandoned branches — that time was really spent), while
// the current round uses the larger of its synced value and the live timer.
func (s *Session) UsedSec(liveSec int) int {
	used := 0
	curID := s.CurrentRoundID
	for _, r := range s.Rounds {
		if r.ID == curID {
			v := r.ActualSec
			if liveSec > v {
				v = liveSec
			}
			used += v
		} else {
			used += r.ActualSec
		}
	}
	return used
}

// BudgetView reports budget against actual elapsed time.
type BudgetView struct {
	BudgetSec    int  `json:"budgetSec"`
	UsedSec      int  `json:"usedSec"`
	LiveSec      int  `json:"liveSec"`
	RemainingSec int  `json:"remainingSec"`
	OverSec      int  `json:"overSec"`
	OverBudget   bool `json:"overBudget"`
}

func (s *Session) Budget(liveSec int) BudgetView {
	used := s.UsedSec(liveSec)
	rem := s.BudgetSec - used
	b := BudgetView{BudgetSec: s.BudgetSec, UsedSec: used, LiveSec: liveSec, RemainingSec: rem}
	if rem < 0 {
		b.OverSec = -rem
		b.OverBudget = true
	}
	return b
}

// BranchInfo is the per-edge briefing shown on each branch button.
type BranchInfo struct {
	Edge       Edge         `json:"edge"`
	Card       Card         `json:"card"`
	EstSec     int          `json:"estSec"`
	NewCompIDs []string     `json:"newCompIds"`
	NewComps   []Competency `json:"newComps"`
	EquivNotes []string     `json:"equivNotes"`
	Fits       bool         `json:"fits"`
	OverSec    int          `json:"overSec"`
}

// Plan is one feasible (or over-budget) downstream route proposal.
type Plan struct {
	Index        int          `json:"index"`
	Route        []string     `json:"route"`
	RouteTitles  []string     `json:"routeTitles"`
	EstSec       int          `json:"estSec"`
	NewCompIDs   []string     `json:"newCompIds"`
	NewComps     []Competency `json:"newComps"`
	EquivNotes   []string     `json:"equivNotes"`
	Fits         bool         `json:"fits"`
	RemainingSec int          `json:"remainingSec"`
	OverSec      int          `json:"overSec"`
	EndCardID    string       `json:"endCardId"`
}

// View is the full state the console renders.
type View struct {
	Session      *Session        `json:"session"`
	Graph        Graph           `json:"graph"`
	CurrentCard  *Card           `json:"currentCard"`
	CurrentRound *Round          `json:"currentRound"`
	Trail        []TrailNodeView `json:"trail"`
	Coverage     CoverageReport  `json:"coverage"`
	Budget       BudgetView      `json:"budget"`
	Branches     []BranchInfo    `json:"branches"`
	Plans        []Plan          `json:"plans"`
}

// TrailNodeView pairs a trail round with its card and active evidence count.
type TrailNodeView struct {
	Round       *Round `json:"round"`
	Card        Card   `json:"card"`
	ActiveCount int    `json:"activeEvidenceCount"`
}

// BuildView assembles the rendering state. liveSec is the console's running
// stopwatch for the current card (pass -1 to use recorded actual only).
func (s *Session) BuildView(liveSec int) *View {
	if liveSec < 0 {
		liveSec = 0
	}
	cov := s.CoverageReport(liveSec)
	budget := s.Budget(liveSec)
	cur, _ := s.CurrentCard()
	curRound := s.CurrentRound()

	v := &View{
		Session:      s,
		Graph:        s.Graph,
		CurrentCard:  cur,
		CurrentRound: curRound,
		Coverage:     cov,
		Budget:       budget,
		Branches:     []BranchInfo{},
		Plans:        []Plan{},
	}
	for _, rid := range s.Trail {
		r := s.RoundByID(rid)
		if r == nil {
			continue
		}
		c, ok := s.Graph.Card(r.CardID)
		if !ok {
			continue
		}
		n := 0
		for _, e := range s.Evidence {
			if e.Active && e.RoundID == r.ID {
				n++
			}
		}
		v.Trail = append(v.Trail, TrailNodeView{Round: r, Card: *c, ActiveCount: n})
	}
	if cur != nil {
		v.Branches = s.buildBranches(cur, cov.CoveredSet, budget.RemainingSec)
		v.Plans = s.buildPlans(cur, cov.CoveredSet, budget.RemainingSec)
	}
	return v
}

func (s *Session) compNames(ids []string) []Competency {
	cm := s.Graph.CompMap()
	out := []Competency{}
	for _, id := range ids {
		if c, ok := cm[id]; ok {
			out = append(out, *c)
		}
	}
	return out
}

// equivNotesForRoute explains equivalence dedup along a candidate route,
// including partners already confirmed on the active path.
func (s *Session) equivNotesForRoute(route []string, covered map[string]bool) []string {
	notes := []string{}
	groupCards := map[string][]string{}
	for _, cid := range route {
		c, ok := s.Graph.Card(cid)
		if ok && c.EquivGroup != "" {
			groupCards[c.EquivGroup] = append(groupCards[c.EquivGroup], cid)
		}
	}
	for g, cards := range groupCards {
		if len(cards) > 1 {
			notes = append(notes, fmt.Sprintf("等价追问组 %s 中 %s 与 %s 情境等价，能力点只计一次覆盖", g, cards[0], cards[1]))
		}
	}
	// A route card whose equiv partner already has active evidence.
	activeGroupComp := map[string]map[string]bool{} // group -> comps covered via active sources
	for _, e := range s.ActiveEvidence() {
		c, ok := s.Graph.Card(e.CardID)
		if ok && c.EquivGroup != "" {
			if activeGroupComp[c.EquivGroup] == nil {
				activeGroupComp[c.EquivGroup] = map[string]bool{}
			}
			activeGroupComp[c.EquivGroup][e.CompID] = true
		}
	}
	for _, cid := range route {
		c, ok := s.Graph.Card(cid)
		if !ok || c.EquivGroup == "" {
			continue
		}
		for comp, seen := range activeGroupComp[c.EquivGroup] {
			if seen && containsString(c.Covers, comp) && covered[comp] {
				notes = append(notes, fmt.Sprintf("%s 与已问过的等价追问同组（%s），%s 已覆盖，本卡不新增计数",
					c.ID, c.EquivGroup, s.compName(comp)))
			}
		}
	}
	return dedupStrings(notes)
}

func (s *Session) compName(id string) string {
	if c, ok := s.Graph.CompMap()[id]; ok {
		return c.Name
	}
	return id
}

func containsString(xs []string, x string) bool {
	for _, v := range xs {
		if v == x {
			return true
		}
	}
	return false
}

func dedupStrings(xs []string) []string {
	seen := map[string]bool{}
	out := []string{}
	for _, x := range xs {
		if !seen[x] {
			seen[x] = true
			out = append(out, x)
		}
	}
	return out
}

func (s *Session) buildBranches(cur *Card, covered map[string]bool, remaining int) []BranchInfo {
	out := []BranchInfo{}
	for _, e := range cur.Edges {
		target, ok := s.Graph.Card(e.To)
		if !ok {
			continue
		}
		bi := BranchInfo{Edge: e, Card: *target, EstSec: target.EstSec, NewCompIDs: []string{}, EquivNotes: []string{}}
		for _, cid := range target.Covers {
			if !covered[cid] {
				bi.NewCompIDs = append(bi.NewCompIDs, cid)
			}
		}
		bi.NewComps = s.compNames(bi.NewCompIDs)
		bi.EquivNotes = s.equivNotesForRoute([]string{target.ID}, covered)
		if target.EstSec <= remaining {
			bi.Fits = true
		} else {
			bi.OverSec = target.EstSec - remaining
		}
		out = append(out, bi)
	}
	return out
}

const (
	planMaxDepth = 7
	planMaxCount = 24
)

// buildPlans enumerates simple downstream routes (DFS, bounded) and ranks
// them. Routes over budget are kept: the instructor may still choose them,
// and the plan explicitly reports added coverage and the overrun seconds.
func (s *Session) buildPlans(cur *Card, covered map[string]bool, remaining int) []Plan {
	plans := []Plan{}
	var dfs func(start *Card, route []string, est int)
	dfs = func(c *Card, route []string, est int) {
		if len(plans) >= planMaxCount || len(route) >= planMaxDepth {
			return
		}
		for _, e := range c.Edges {
			next, ok := s.Graph.Card(e.To)
			if !ok {
				continue
			}
			if containsString(route, next.ID) || next.ID == cur.ID {
				continue // simple path only (editable graphs may contain cycles)
			}
			newRoute := append(append([]string{}, route...), next.ID)
			newEst := est + next.EstSec
			plans = append(plans, s.makePlan(0, cur, newRoute, newEst, covered, remaining))
			dfs(next, newRoute, newEst)
		}
	}
	dfs(cur, []string{}, 0)

	sort.SliceStable(plans, func(i, j int) bool {
		a, b := plans[i], plans[j]
		if a.Fits != b.Fits {
			return a.Fits // fitting routes first
		}
		if a.OverSec != b.OverSec {
			return a.OverSec < b.OverSec
		}
		if len(a.NewCompIDs) != len(b.NewCompIDs) {
			return len(a.NewCompIDs) > len(b.NewCompIDs)
		}
		return a.EstSec < b.EstSec
	})
	for i := range plans {
		plans[i].Index = i + 1
	}
	if len(plans) > 8 {
		plans = plans[:8]
	}
	return plans
}

func (s *Session) makePlan(_ int, _ *Card, route []string, est int, covered map[string]bool, remaining int) Plan {
	newSet := map[string]bool{}
	for _, cid := range route {
		c, ok := s.Graph.Card(cid)
		if !ok {
			continue
		}
		for _, cp := range c.Covers {
			if !covered[cp] {
				newSet[cp] = true
			}
		}
	}
	newIDs := []string{}
	for _, c := range s.Graph.Competencies {
		if newSet[c.ID] {
			newIDs = append(newIDs, c.ID)
		}
	}
	titles := []string{}
	for _, cid := range route {
		if c, ok := s.Graph.Card(cid); ok {
			titles = append(titles, c.Title)
		}
	}
	p := Plan{
		Route:        route,
		RouteTitles:  titles,
		EstSec:       est,
		NewCompIDs:   newIDs,
		NewComps:     s.compNames(newIDs),
		EquivNotes:   s.equivNotesForRoute(route, covered),
		RemainingSec: remaining,
		EndCardID:    route[len(route)-1],
	}
	if est <= remaining {
		p.Fits = true
	} else {
		p.OverSec = est - remaining
	}
	return p
}
