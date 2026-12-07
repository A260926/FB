package main

import (
	"encoding/json"
	"fmt"
	"strconv"
	"strings"
)

// ConflictReason is shown on conflicted proposals and is part of the stored
// meaning so it survives export/import.
func ConflictReason(prID string, accepted []string, atoms []string) string {
	return fmt.Sprintf(
		"提案 %s 的删除范围与已接受提案 %s 相交于原子 %s；该范围已失效，不能继续接受或拒绝。",
		prID, strings.Join(accepted, "、"), strings.Join(atoms, "、"))
}

// applyAccept mutates the clone. It enforces the conflict rule: any pending
// proposal whose delete range intersects the accepted range becomes
// conflicted, and is never auto-decided by list order.
func applyAccept(p *Project, target *Proposal) error {
	if target.Status != StatusPending {
		return &DecisionError{Status: 409, Message: "proposal is already decided"}
	}
	// A pending proposal may never be accepted over an already accepted
	// range. Such an imported state is resolved by the user, not by list
	// order: the request changes nothing.
	for i := range p.Proposals {
		other := &p.Proposals[i]
		if other.ID == target.ID || other.Status != StatusAccepted {
			continue
		}
		if inter := intersectDelete(p.Atoms, target.Delete, other.Delete); len(inter) > 0 {
			return &DecisionError{Status: 409, Message: fmt.Sprintf(
				"proposal %s intersects accepted proposal %s at atom %s",
				target.ID, other.ID, inter[0])}
		}
	}
	target.Status = StatusAccepted
	target.Conflict = nil
	for i := range p.Proposals {
		other := &p.Proposals[i]
		if other.ID == target.ID || other.Status != StatusPending {
			continue
		}
		inter := intersectDelete(p.Atoms, target.Delete, other.Delete)
		if len(inter) == 0 {
			continue
		}
		other.Status = StatusConflicted
		other.Conflict = &Conflict{
			With:   []string{target.ID},
			Atoms:  inter,
			Reason: ConflictReason(other.ID, []string{target.ID}, inter),
		}
	}
	return nil
}

func applyReject(target *Proposal) error {
	if target.Status != StatusPending {
		return &DecisionError{Status: 409, Message: "proposal is already decided"}
	}
	target.Status = StatusRejected
	return nil
}

type DecisionError struct {
	Status  int
	Message string
}

func (e *DecisionError) Error() string { return e.Message }

type EditError struct {
	Status  int
	Message string
}

func (e *EditError) Error() string { return e.Message }

type NewAtom struct {
	Text string `json:"text"`
	ID   string `json:"id,omitempty"`
}

type NewProposal struct {
	Author string    `json:"author"`
	Delete []string  `json:"delete"`
	Insert []NewAtom `json:"insert"`
	After  string    `json:"after"`
}

type NewComment struct {
	ID    string   `json:"id,omitempty"`
	Text  string   `json:"text"`
	Start Endpoint `json:"start"`
	End   Endpoint `json:"end"`
}

func (p *Project) allAtomIDs() map[string]bool {
	ids := make(map[string]bool)
	for _, atom := range p.Atoms {
		ids[atom.ID] = true
	}
	for i := range p.Proposals {
		for _, atom := range p.Proposals[i].Insert {
			ids[atom.ID] = true
		}
	}
	return ids
}

func (p *Project) allProposalIDs() map[string]bool {
	ids := make(map[string]bool)
	for i := range p.Proposals {
		ids[p.Proposals[i].ID] = true
	}
	return ids
}

func (p *Project) allCommentIDs() map[string]bool {
	ids := make(map[string]bool)
	for _, c := range p.Comments {
		ids[c.ID] = true
	}
	return ids
}

func freshID(prefix string, taken map[string]bool) string {
	for n := 1; ; n++ {
		id := prefix + "-" + strconv.Itoa(n)
		if !taken[id] {
			return id
		}
	}
}

// applyCreateProposal adds a new pending replacement proposal. Delete atoms
// must all be baseline atoms; insert ids are generated when omitted and must
// be new; after must be a baseline atom.
func applyCreateProposal(p *Project, in *NewProposal) (*Proposal, error) {
	if in.Author == "" {
		return nil, &EditError{Status: 400, Message: "missing author at proposal.author"}
	}
	if len(in.Delete) == 0 && len(in.Insert) == 0 {
		return nil, &EditError{Status: 400, Message: "proposal must delete or insert something"}
	}
	baseIDs := make(map[string]bool)
	baseOrder := make([]string, len(p.Atoms))
	for i, atom := range p.Atoms {
		baseIDs[atom.ID] = true
		baseOrder[i] = atom.ID
	}
	seen := make(map[string]bool)
	firstIdx := -1
	for j, atomID := range in.Delete {
		if !baseIDs[atomID] {
			return nil, &EditError{Status: 400, Message: fmt.Sprintf("dangling atom at proposal.delete[%d]", j)}
		}
		if seen[atomID] {
			return nil, &EditError{Status: 400, Message: fmt.Sprintf("duplicate atom at proposal.delete[%d]", j)}
		}
		seen[atomID] = true
		if idx, ok := baseIndex(p, atomID); ok && (firstIdx < 0 || idx < firstIdx) {
			firstIdx = idx
		}
	}
	after := in.After
	if after == "" {
		if firstIdx < 0 {
			return nil, &EditError{Status: 400, Message: "missing after at proposal.after"}
		}
		// Insert immediately after the baseline atom preceding the replaced
		// range. When the range starts at the first atom, use that atom: its
		// inserted text still lands inside the replaced slot.
		if firstIdx > 0 {
			after = baseOrder[firstIdx-1]
		} else {
			after = baseOrder[0]
		}
	}
	if _, ok := baseIndex(p, after); !ok {
		return nil, &EditError{Status: 400, Message: "dangling atom at proposal.after"}
	}
	taken := p.allAtomIDs()
	insert := make([]Atom, 0, len(in.Insert))
	insertSeen := make(map[string]bool)
	for j, na := range in.Insert {
		id := na.ID
		if id == "" {
			id = freshID("i", union(taken, insertSeen))
		} else {
			if taken[id] || insertSeen[id] {
				return nil, &EditError{Status: 400, Message: fmt.Sprintf("duplicate id at proposal.insert[%d].id", j)}
			}
		}
		insertSeen[id] = true
		if na.Text == "" {
			return nil, &EditError{Status: 400, Message: fmt.Sprintf("missing text at proposal.insert[%d].text", j)}
		}
		insert = append(insert, Atom{ID: id, Text: na.Text})
	}
	id := freshID("p", p.allProposalIDs())
	prop := Proposal{
		ID: id, Author: in.Author, Delete: append([]string{}, in.Delete...),
		Insert: insert, After: after, Status: StatusPending,
	}
	// A replacement of a range that an accepted proposal already deleted
	// can never be applied. Store it as conflicted immediately with the
	// same explanation a decision-time conflict would have.
	with := make([]string, 0)
	atoms := make([]string, 0)
	for i := range p.Proposals {
		other := &p.Proposals[i]
		if other.Status != StatusAccepted {
			continue
		}
		inter := intersectDelete(p.Atoms, other.Delete, prop.Delete)
		if len(inter) == 0 {
			continue
		}
		with = append(with, other.ID)
		for _, atomID := range inter {
			if !containsString(atoms, atomID) {
				atoms = append(atoms, atomID)
			}
		}
	}
	if len(with) > 0 {
		prop.Status = StatusConflicted
		prop.Conflict = &Conflict{With: with, Atoms: atoms, Reason: ConflictReason(id, with, atoms)}
	}
	p.Proposals = append(p.Proposals, prop)
	return p.Proposals[len(p.Proposals)-1].clonePointer(), nil
}

func union(a, b map[string]bool) map[string]bool {
	out := make(map[string]bool, len(a)+len(b))
	for k := range a {
		out[k] = true
	}
	for k := range b {
		out[k] = true
	}
	return out
}

func (pr *Proposal) clonePointer() *Proposal {
	cp := *pr
	cp.Delete = append([]string{}, pr.Delete...)
	cp.Insert = append([]Atom{}, pr.Insert...)
	if pr.Conflict != nil {
		cf := *pr.Conflict
		cf.With = append([]string{}, pr.Conflict.With...)
		cf.Atoms = append([]string{}, pr.Conflict.Atoms...)
		cp.Conflict = &cf
	}
	return &cp
}

func applyCreateComment(p *Project, in *NewComment) (*Comment, error) {
	if in.Text == "" {
		return nil, &EditError{Status: 400, Message: "missing text at comment.text"}
	}
	if err := ValidateCommentAgainstProject(p, &Comment{
		ID: "candidate", Text: in.Text, Start: in.Start, End: in.End,
	}); err != nil {
		return nil, &EditError{Status: 400, Message: err.Error()}
	}
	id := in.ID
	if id == "" {
		id = freshID("n", p.allCommentIDs())
	} else if p.allCommentIDs()[id] {
		return nil, &EditError{Status: 400, Message: "duplicate id at comment.id"}
	}
	c := Comment{ID: id, Text: in.Text, Start: in.Start, End: in.End}
	p.Comments = append(p.Comments, c)
	return &p.Comments[len(p.Comments)-1], nil
}

func (p *Project) findComment(id string) (*Comment, bool) {
	for i := range p.Comments {
		if p.Comments[i].ID == id {
			return &p.Comments[i], true
		}
	}
	return nil, false
}

func (p *Project) removeComment(id string) bool {
	for i := range p.Comments {
		if p.Comments[i].ID == id {
			p.Comments = append(p.Comments[:i], p.Comments[i+1:]...)
			return true
		}
	}
	return false
}

func marshalProject(p *Project) ([]byte, error) {
	return json.MarshalIndent(p, "", "  ")
}
