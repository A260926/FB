package main

import (
	"fmt"
	"strings"
)

// Piece is one atom placed in a view. OrigIndex is its position in the
// canonical order that includes every baseline atom and every inserted atom
// from every proposal, decided or not. That order is stable across decisions,
// so comments can be moved from one view to another without losing atom
// identity.
type Piece struct {
	AtomID     string `json:"atom"`
	Text       string `json:"text"`
	Kind       string `json:"kind"` // "baseline" or "insert"
	ProposalID string `json:"proposalId,omitempty"`
	Author     string `json:"author,omitempty"`
	Status     string `json:"status,omitempty"`
	Deleted    bool   `json:"deleted,omitempty"`
	Marks      []Mark `json:"marks,omitempty"`
	OrigIndex  int    `json:"-"`
}

// Mark records that a proposal touches a baseline atom in the review view.
type Mark struct {
	ProposalID string `json:"proposalId"`
	Author     string `json:"author"`
	Status     string `json:"status"`
}

type CommentOriginal struct {
	Start Endpoint `json:"start"`
	End   Endpoint `json:"end"`
}

// CommentView is a comment resolved against one concrete view.
type CommentView struct {
	ID       string          `json:"id"`
	Text     string          `json:"text"`
	Status   string          `json:"status"` // "attached" or "orphan"
	Start    Endpoint        `json:"start"`
	End      Endpoint        `json:"end"`
	Atoms    []string        `json:"atoms"`
	Original CommentOriginal `json:"original"`
	Reason   string          `json:"reason,omitempty"`
}

// View is the complete derived meaning of one text view.
type View struct {
	Mode     string        `json:"mode"`
	Text     string        `json:"text"`
	Pieces   []Piece       `json:"pieces"`
	Comments []CommentView `json:"comments"`
}

const (
	ViewOriginal = "original"
	ViewFinal    = "final"
	ViewReview   = "review"
	ViewProject  = "project"
)

// originalPieces builds the canonical order. Baseline atoms stay in array
// order. Every proposal's inserted atoms follow the baseline atom named by
// its `after`, ordered by proposal array order then insertion order. The
// format validator guarantees `after` names a baseline atom.
func originalPieces(p *Project) []Piece {
	pieces := make([]Piece, 0, len(p.Atoms))
	idx := 0
	for i := range p.Atoms {
		atom := p.Atoms[i]
		pieces = append(pieces, Piece{
			AtomID: atom.ID, Text: atom.Text, Kind: "baseline", OrigIndex: idx,
		})
		idx++
		for j := range p.Proposals {
			pr := &p.Proposals[j]
			if pr.After != atom.ID {
				continue
			}
			for k := range pr.Insert {
				ins := pr.Insert[k]
				pieces = append(pieces, Piece{
					AtomID: ins.ID, Text: ins.Text, Kind: "insert",
					ProposalID: pr.ID, Author: pr.Author, Status: pr.Status,
					OrigIndex: idx,
				})
				idx++
			}
		}
	}
	return pieces
}

func proposalMarks(p *Project, atomID string) []Mark {
	var marks []Mark
	for i := range p.Proposals {
		pr := &p.Proposals[i]
		// A rejected proposal no longer proposes any change, so the review
		// view does not mark text on its behalf.
		if pr.Status == StatusRejected {
			continue
		}
		if containsString(pr.Delete, atomID) {
			marks = append(marks, Mark{ProposalID: pr.ID, Author: pr.Author, Status: pr.Status})
		}
	}
	return marks
}

func deletedByAccepted(p *Project, atomID string) bool {
	for i := range p.Proposals {
		pr := &p.Proposals[i]
		if pr.Status == StatusAccepted && containsString(pr.Delete, atomID) {
			return true
		}
	}
	return false
}

func acceptedProposal(p *Project, id string) (*Proposal, bool) {
	for i := range p.Proposals {
		if p.Proposals[i].ID == id && p.Proposals[i].Status == StatusAccepted {
			return &p.Proposals[i], true
		}
	}
	return nil, false
}

// buildPieces filters the canonical order for a view. Pending and conflicted
// proposals never contribute text to the final view; only accepted ones do.
func buildPieces(p *Project, mode string) []Piece {
	all := originalPieces(p)
	out := make([]Piece, 0, len(all))
	for _, piece := range all {
		switch mode {
		case ViewOriginal:
			if piece.Kind != "baseline" {
				continue
			}
			out = append(out, piece)
		case ViewFinal:
			if piece.Kind == "baseline" {
				if deletedByAccepted(p, piece.AtomID) {
					continue
				}
				out = append(out, piece)
			} else {
				if pr, ok := acceptedProposal(p, piece.ProposalID); ok {
					piece.Author = pr.Author
					piece.Status = pr.Status
					out = append(out, piece)
				}
			}
		case ViewReview:
			p2 := piece
			if p2.Kind == "baseline" {
				p2.Deleted = deletedByAccepted(p, p2.AtomID)
				p2.Marks = proposalMarks(p, p2.AtomID)
			} else {
				if pr, ok := findProposal(p, p2.ProposalID); ok && pr.Status == StatusRejected {
					continue
				}
				if pr, ok := findProposal(p, p2.ProposalID); ok {
					p2.Author = pr.Author
					p2.Status = pr.Status
				}
			}
			out = append(out, p2)
		}
	}
	return out
}

func endpointBoundary(orig map[string]int, ep Endpoint) (int, bool) {
	idx, ok := orig[ep.Atom]
	if !ok {
		return 0, false
	}
	if ep.Side == SideAfter {
		return idx + 1, true
	}
	return idx, true
}

// resolveEndpoint anchors an endpoint to a concrete gap in a view. When the
// named atom is still present the endpoint keeps its exact atom/side
// attribution. When it was really removed, the endpoint falls into the atom's
// original gap and is expressed against the surviving neighbour chosen by its
// original left/right bias: "before" leans left, "after" leans right.
func resolveEndpoint(pieces []Piece, viewIndex map[string]int, orig map[string]int, ep Endpoint) (Endpoint, int, bool) {
	boundary, ok := endpointBoundary(orig, ep)
	if !ok {
		return Endpoint{}, 0, false
	}
	if k, present := viewIndex[ep.Atom]; present {
		if ep.Side == SideAfter {
			return ep, k + 1, true
		}
		return ep, k, true
	}
	pos := 0
	for _, piece := range pieces {
		if piece.OrigIndex < boundary {
			pos++
		}
	}
	hasLeft := pos > 0
	hasRight := pos < len(pieces)
	if ep.Side == SideBefore {
		if hasLeft {
			return Endpoint{Atom: pieces[pos-1].AtomID, Side: SideAfter}, pos, true
		}
		if hasRight {
			return Endpoint{Atom: pieces[pos].AtomID, Side: SideBefore}, pos, true
		}
	} else {
		if hasRight {
			return Endpoint{Atom: pieces[pos].AtomID, Side: SideBefore}, pos, true
		}
		if hasLeft {
			return Endpoint{Atom: pieces[pos-1].AtomID, Side: SideAfter}, pos, true
		}
	}
	return Endpoint{}, 0, false
}

func indexPieces(pieces []Piece) map[string]int {
	m := make(map[string]int, len(pieces))
	for i, piece := range pieces {
		m[piece.AtomID] = i
	}
	return m
}

func originalIndex(p *Project) map[string]int {
	m := make(map[string]int)
	for _, piece := range originalPieces(p) {
		m[piece.AtomID] = piece.OrigIndex
	}
	return m
}

// carrierAtoms returns the atoms whose text actually lies inside the original
// comment range and are present in this view. The order follows the view.
func carrierAtoms(pieces []Piece, viewIndex map[string]int, bs, be int) []string {
	atoms := make([]string, 0)
	for _, piece := range pieces {
		if bs <= piece.OrigIndex && piece.OrigIndex < be {
			if _, present := viewIndex[piece.AtomID]; present {
				atoms = append(atoms, piece.AtomID)
			}
		}
	}
	return atoms
}

func resolveComments(p *Project, pieces []Piece, mode string) []CommentView {
	orig := originalIndex(p)
	viewIndex := indexPieces(pieces)
	out := make([]CommentView, 0, len(p.Comments))
	for i := range p.Comments {
		c := &p.Comments[i]
		cv := CommentView{
			ID: c.ID, Text: c.Text,
			Original: CommentOriginal{Start: c.Start, End: c.End},
		}
		bs, okStart := endpointBoundary(orig, c.Start)
		be, okEnd := endpointBoundary(orig, c.End)
		if !okStart || !okEnd || bs > be {
			cv.Status = "orphan"
			cv.Start = c.Start
			cv.End = c.End
			cv.Atoms = []string{}
			cv.Reason = "comment endpoints no longer resolve in this view"
			out = append(out, cv)
			continue
		}
		cv.Atoms = carrierAtoms(pieces, viewIndex, bs, be)
		if be > bs && len(cv.Atoms) == 0 {
			cv.Status = "orphan"
			cv.Start = c.Start
			cv.End = c.End
			cv.Reason = "the commented range has no surviving text in this view"
			out = append(out, cv)
			continue
		}
		rs, _, okS := resolveEndpoint(pieces, viewIndex, orig, c.Start)
		re, _, okE := resolveEndpoint(pieces, viewIndex, orig, c.End)
		if !okS || !okE {
			cv.Status = "orphan"
			cv.Start = c.Start
			cv.End = c.End
			cv.Reason = "the commented range has no carrier in this view"
			out = append(out, cv)
			continue
		}
		cv.Status = "attached"
		cv.Start = rs
		cv.End = re
		out = append(out, cv)
	}
	return out
}

func piecesText(pieces []Piece) string {
	var b strings.Builder
	for _, piece := range pieces {
		b.WriteString(piece.Text)
	}
	return b.String()
}

// BuildView derives one view from the single stored project meaning.
func BuildView(p *Project, mode string) View {
	pieces := buildPieces(p, mode)
	comments := resolveComments(p, pieces, mode)
	return View{Mode: mode, Text: piecesText(pieces), Pieces: pieces, Comments: comments}
}

func (p *Project) clone() *Project {
	raw, err := marshalProject(p)
	if err != nil {
		panic(err)
	}
	cp, err := ParseProject(raw)
	if err != nil {
		panic(fmt.Sprintf("clone failed: %v", err))
	}
	return cp
}

// ValidateCommentAgainstProject checks a standalone comment payload (used
// when creating or updating comments) with the same rules as import.
func ValidateCommentAgainstProject(p *Project, c *Comment) error {
	orig := originalIndex(p)
	if c.ID == "" {
		return projectErrorf("missing id at comment.id")
	}
	for _, ep := range []struct {
		name string
		v    Endpoint
	}{{"start", c.Start}, {"end", c.End}} {
		if _, ok := orig[ep.v.Atom]; !ok {
			return projectErrorf("dangling atom at comment.%s.atom", ep.name)
		}
		if !isOneOf(ep.v.Side, SideBefore, SideAfter) {
			return projectErrorf("invalid side at comment.%s.side", ep.name)
		}
	}
	bs, _ := endpointBoundary(orig, c.Start)
	be, _ := endpointBoundary(orig, c.End)
	if bs > be {
		return projectErrorf("invalid comment range at comment.start")
	}
	return nil
}
