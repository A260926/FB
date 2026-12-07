package main

import (
	"bytes"
	"encoding/json"
	"fmt"
)

const (
	StatusPending    = "pending"
	StatusAccepted   = "accepted"
	StatusRejected   = "rejected"
	StatusConflicted = "conflicted"

	SideBefore = "before"
	SideAfter  = "after"

	projectFormat = 1
)

// Atom is either a baseline atom (Project.Atoms) or an atom proposed for
// insertion (Proposal.Insert). Its id is permanent and identifies text in
// comments across every view.
type Atom struct {
	ID   string `json:"id"`
	Text string `json:"text"`
}

// Endpoint names a stable gap next to an atom. It is never a string index.
type Endpoint struct {
	Atom string `json:"atom"`
	Side string `json:"side"`
}

type Comment struct {
	ID    string   `json:"id"`
	Start Endpoint `json:"start"`
	End   Endpoint `json:"end"`
	Text  string   `json:"text"`
}

// Conflict explains why a proposal can no longer be decided. With lists the
// accepted proposal(s) whose delete range intersected this proposal's range;
// Atoms is the exact intersection.
type Conflict struct {
	With   []string `json:"with"`
	Atoms  []string `json:"atoms"`
	Reason string   `json:"reason"`
}

type Proposal struct {
	ID       string    `json:"id"`
	Author   string    `json:"author"`
	Delete   []string  `json:"delete"`
	Insert   []Atom    `json:"insert"`
	After    string    `json:"after"`
	Status   string    `json:"status"`
	Conflict *Conflict `json:"conflict,omitempty"`
}

// Project is the complete document. Proposals may omit status in imported
// input; it then defaults to pending.
type Project struct {
	ID        string     `json:"id"`
	Format    int        `json:"format"`
	Atoms     []Atom     `json:"atoms"`
	Proposals []Proposal `json:"proposals"`
	Comments  []Comment  `json:"comments"`
}

type ProjectError struct {
	Message string
}

func (e *ProjectError) Error() string { return e.Message }

func projectErrorf(format string, args ...any) *ProjectError {
	return &ProjectError{Message: fmt.Sprintf(format, args...)}
}

func isOneOf(value string, allowed ...string) bool {
	for _, a := range allowed {
		if value == a {
			return true
		}
	}
	return false
}

func jsonDecodeError(err error) error {
	if se, ok := err.(*json.SyntaxError); ok {
		return projectErrorf("invalid JSON at byte %d: %s", se.Offset, se.Error())
	}
	if ute, ok := err.(*json.UnmarshalTypeError); ok {
		field := ute.Field
		if field == "" {
			field = "project"
		}
		return projectErrorf("invalid JSON value at %s: %s", field, ute.Error())
	}
	return projectErrorf("invalid JSON: %s", err.Error())
}

// ParseProject parses and validates a complete project document. Validation
// completes before the caller is allowed to install the project, so a failed
// import never replaces part of the current project.
func ParseProject(data []byte) (*Project, error) {
	if len(bytes.TrimSpace(data)) == 0 {
		return nil, projectErrorf("invalid JSON at byte 0: empty document")
	}
	var p Project
	if err := json.Unmarshal(data, &p); err != nil {
		return nil, jsonDecodeError(err)
	}
	if err := validateProject(&p); err != nil {
		return nil, err
	}
	return &p, nil
}

func intersectDelete(baseIDs []Atom, a, b []string) []string {
	seen := make(map[string]bool, len(b))
	for _, id := range b {
		seen[id] = true
	}
	out := make([]string, 0)
	for _, atom := range baseIDs {
		if seen[atom.ID] {
			for _, id := range a {
				if id == atom.ID {
					out = append(out, atom.ID)
					break
				}
			}
		}
	}
	return out
}

func containsString(haystack []string, needle string) bool {
	for _, s := range haystack {
		if s == needle {
			return true
		}
	}
	return false
}

func sameStringSet(a, b []string) bool {
	if len(a) != len(b) {
		return false
	}
	for _, s := range a {
		if !containsString(b, s) {
			return false
		}
	}
	return true
}

// validateProject checks the whole document and normalizes omitted status to
// pending. Every error names the field path that failed.
func validateProject(p *Project) error {
	if p.ID == "" {
		return projectErrorf("missing or invalid id at project.id")
	}
	if p.Format != projectFormat {
		return projectErrorf("unsupported format at project.format (expected %d)", projectFormat)
	}
	if p.Atoms == nil {
		return projectErrorf("missing atoms at atoms")
	}
	if p.Proposals == nil {
		return projectErrorf("missing proposals at proposals")
	}
	if p.Comments == nil {
		return projectErrorf("missing comments at comments")
	}

	atomPaths := make(map[string]string, len(p.Atoms))
	atomText := make(map[string]string, len(p.Atoms))
	for i := range p.Atoms {
		atom := &p.Atoms[i]
		path := fmt.Sprintf("atoms[%d].id", i)
		if atom.ID == "" {
			return projectErrorf("missing id at %s", path)
		}
		if _, exists := atomPaths[atom.ID]; exists {
			return projectErrorf("duplicate id at %s", path)
		}
		atomPaths[atom.ID] = path
		atomText[atom.ID] = atom.Text
	}

	proposalIDs := make(map[string]string, len(p.Proposals))
	for i := range p.Proposals {
		pr := &p.Proposals[i]
		path := fmt.Sprintf("proposals[%d]", i)
		if pr.ID == "" {
			return projectErrorf("missing id at %s.id", path)
		}
		if _, exists := proposalIDs[pr.ID]; exists {
			return projectErrorf("duplicate id at %s.id", path)
		}
		proposalIDs[pr.ID] = path

		if pr.Author == "" {
			return projectErrorf("missing author at %s.author", path)
		}
		if pr.Delete == nil {
			return projectErrorf("missing delete at %s.delete", path)
		}
		for j, atomID := range pr.Delete {
			if _, ok := atomPaths[atomID]; !ok {
				return projectErrorf("dangling atom at %s.delete[%d]", path, j)
			}
		}
		if pr.Insert == nil {
			return projectErrorf("missing insert at %s.insert", path)
		}
		for j := range pr.Insert {
			atom := &pr.Insert[j]
			insertPath := fmt.Sprintf("%s.insert[%d].id", path, j)
			if atom.ID == "" {
				return projectErrorf("missing id at %s", insertPath)
			}
			if _, exists := atomPaths[atom.ID]; exists {
				return projectErrorf("duplicate id at %s", insertPath)
			}
			atomPaths[atom.ID] = insertPath
			atomText[atom.ID] = atom.Text
		}
		if pr.After == "" {
			return projectErrorf("missing after at %s.after", path)
		}
		// after must name a baseline atom: insertions are anchored to the
		// stable baseline positions, not to another proposal's inserted text.
		if _, ok := baseIndex(p, pr.After); !ok {
			return projectErrorf("dangling atom at %s.after", path)
		}

		if pr.Status == "" {
			pr.Status = StatusPending
		}
		if !isOneOf(pr.Status, StatusPending, StatusAccepted, StatusRejected, StatusConflicted) {
			return projectErrorf("invalid status at %s.status", path)
		}

		switch pr.Status {
		case StatusConflicted:
			if pr.Conflict == nil {
				return projectErrorf("missing conflict at %s.conflict", path)
			}
		default:
			if pr.Conflict != nil {
				return projectErrorf("unexpected conflict at %s.conflict", path)
			}
		}
	}

	// Conflicted proposals must point at accepted decisions and at the exact
	// intersection of their delete ranges.
	for i := range p.Proposals {
		pr := &p.Proposals[i]
		if pr.Status != StatusConflicted {
			continue
		}
		path := fmt.Sprintf("proposals[%d].conflict", i)
		cf := pr.Conflict
		if len(cf.With) == 0 {
			return projectErrorf("missing conflict source at %s.with", path)
		}
		if len(cf.Atoms) == 0 {
			return projectErrorf("missing conflict range at %s.atoms", path)
		}
		for j, otherID := range cf.With {
			other, ok := findProposal(p, otherID)
			if !ok {
				return projectErrorf("dangling proposal at %s.with[%d]", path, j)
			}
			if other.Status != StatusAccepted {
				return projectErrorf("conflict source is not accepted at %s.with[%d]", path, j)
			}
			if len(intersectDelete(p.Atoms, other.Delete, pr.Delete)) == 0 {
				return projectErrorf("conflict source does not intersect at %s.with[%d]", path, j)
			}
		}
		unionInter := make([]string, 0)
		for _, otherID := range cf.With {
			other, _ := findProposal(p, otherID)
			for _, atomID := range intersectDelete(p.Atoms, other.Delete, pr.Delete) {
				if !containsString(unionInter, atomID) {
					unionInter = append(unionInter, atomID)
				}
			}
		}
		if !sameStringSet(cf.Atoms, unionInter) {
			return projectErrorf("conflict range mismatch at %s.atoms", path)
		}
		for j, atomID := range cf.Atoms {
			if _, ok := atomPathForBase(atomID, p); !ok {
				return projectErrorf("dangling atom at %s.atoms[%d]", path, j)
			}
			if !containsString(pr.Delete, atomID) {
				return projectErrorf("conflict atom not in proposal delete at %s.atoms[%d]", path, j)
			}
		}
		if cf.Reason == "" {
			return projectErrorf("missing reason at %s.reason", path)
		}
	}

	// Two accepted delete ranges may not overlap. Such an imported state
	// cannot be interpreted unambiguously and is rejected atomically.
	for i := 0; i < len(p.Proposals); i++ {
		if p.Proposals[i].Status != StatusAccepted {
			continue
		}
		for j := i + 1; j < len(p.Proposals); j++ {
			if p.Proposals[j].Status != StatusAccepted {
				continue
			}
			inter := intersectDelete(p.Atoms, p.Proposals[i].Delete, p.Proposals[j].Delete)
			if len(inter) > 0 {
				return projectErrorf(
					"overlapping accepted decisions at proposals[%d].delete and proposals[%d].delete (atom %s)",
					i, j, inter[0])
			}
		}
	}

	commentIDs := make(map[string]bool, len(p.Comments))
	for i := range p.Comments {
		c := &p.Comments[i]
		path := fmt.Sprintf("comments[%d]", i)
		if c.ID == "" {
			return projectErrorf("missing id at %s.id", path)
		}
		if commentIDs[c.ID] {
			return projectErrorf("duplicate id at %s.id", path)
		}
		commentIDs[c.ID] = true

		for _, ep := range []struct {
			name string
			v    Endpoint
		}{{"start", c.Start}, {"end", c.End}} {
			if ep.v.Atom == "" {
				return projectErrorf("missing atom at %s.%s.atom", path, ep.name)
			}
			if _, ok := atomText[ep.v.Atom]; !ok {
				return projectErrorf("dangling atom at %s.%s.atom", path, ep.name)
			}
			if !isOneOf(ep.v.Side, SideBefore, SideAfter) {
				return projectErrorf("invalid side at %s.%s.side", path, ep.name)
			}
		}
		// Baseline endpoints have a simple total order. Inserted-atom
		// endpoints are allowed regardless of here; their binding to a gap
		// is resolved per view.
		if si, sok := baseIndex(p, c.Start.Atom); sok {
			if ei, eok := baseIndex(p, c.End.Atom); eok {
				sc := si * 2
				if c.Start.Side == SideAfter {
					sc++
				}
				ec := ei * 2
				if c.End.Side == SideAfter {
					ec++
				}
				if sc > ec {
					return projectErrorf("invalid comment range at %s.start", path)
				}
			}
		}
	}
	return nil
}

func findProposal(p *Project, id string) (*Proposal, bool) {
	for i := range p.Proposals {
		if p.Proposals[i].ID == id {
			return &p.Proposals[i], true
		}
	}
	return nil, false
}

func baseIndex(p *Project, atomID string) (int, bool) {
	for i := range p.Atoms {
		if p.Atoms[i].ID == atomID {
			return i, true
		}
	}
	return 0, false
}

func atomPathForBase(atomID string, p *Project) (int, bool) {
	return baseIndex(p, atomID)
}
