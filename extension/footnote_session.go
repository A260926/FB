package extension

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"sort"
	"unicode/utf8"

	gast "github.com/yuin/goldmark/v2/ast"
	east "github.com/yuin/goldmark/v2/extension/ast"
	"github.com/yuin/goldmark/v2/parser"
	"github.com/yuin/goldmark/v2/renderer/html"
)

// FootnoteEdit describes a replacement of a byte range of the old document.
//
// Start and End are a half-open UTF-8 byte range in the old document, and
// Text is the replacement text. All edits passed to a single call to
// [FootnoteSession.Apply] are interpreted in the coordinates of the old
// document and must not overlap.
type FootnoteEdit struct {
	Start int
	End   int
	Text  []byte
}

// FootnoteReferenceInfo describes a footnote reference found in a snapshot.
//
// Start and End are a half-open UTF-8 byte range of the complete reference
// marker in the snapshot's source text, including the square brackets and
// the caret (for example, the range of "[^label]").
type FootnoteReferenceInfo struct {
	// Label is the label of the reference, without the "[^" and "]" delimiters.
	Label string

	// AnchorID is the stable DOM anchor id of the reference. It is used as
	// the id of the reference element and as the target of the matching
	// backlink.
	AnchorID string

	// Start is the inclusive start byte offset of the reference marker.
	Start int

	// End is the exclusive end byte offset of the reference marker.
	End int
}

// FootnoteSnapshot is an immutable view of a footnote session at a point in
// time.
type FootnoteSnapshot struct {
	// HTML is the rendered HTML of the whole document.
	HTML string

	// References lists the footnote references of the document in source
	// order.
	References []FootnoteReferenceInfo
}

// FootnoteSession tracks footnote reference identities across incremental
// edits of a Markdown document.
//
// References that are not touched by an edit keep their AnchorID even when
// the edits shift their positions. Display numbers, reference hrefs,
// definition ids and backlinks are recomputed from the new document.
//
// A FootnoteSession is not safe for concurrent use.
type FootnoteSession struct {
	documentKey string
	anchorBase  string
	source      []byte
	refs        []sessionFootnoteRef
	snapshot    FootnoteSnapshot
	nextAnchor  int64
}

type sessionFootnoteRef struct {
	label  string
	anchor string
	start  int
	end    int
}

type parsedFootnoteRef struct {
	node  *east.FootnoteReference
	label string
	start int
	end   int
}

// NewFootnoteSession creates a footnote session for the given document key
// and source text.
//
// The document key separates the identity space of distinct documents: anchor
// ids generated for different document keys cannot collide. The source text
// must be valid UTF-8.
func NewFootnoteSession(documentKey string, source []byte) *FootnoteSession {
	sum := sha256.Sum256([]byte(documentKey))
	s := &FootnoteSession{
		documentKey: documentKey,
		anchorBase:  hex.EncodeToString(sum[:8]),
	}
	s.source = append([]byte(nil), source...)

	root, parsed := parseFootnoteRefs(s.source)
	refs := make([]sessionFootnoteRef, 0, len(parsed))
	for _, ref := range parsed {
		ref.node.AnchorID = s.freshAnchor()
		refs = append(refs, sessionFootnoteRef{
			label:  ref.label,
			anchor: ref.node.AnchorID,
			start:  ref.start,
			end:    ref.end,
		})
	}
	s.refs = refs
	s.snapshot = FootnoteSnapshot{
		HTML:       renderFootnoteDocument(root, s.source),
		References: referenceInfos(s.source, parsed),
	}
	return s
}

// Snapshot returns the current snapshot of the session.
func (s *FootnoteSession) Snapshot() FootnoteSnapshot {
	refs := make([]FootnoteReferenceInfo, len(s.snapshot.References))
	copy(refs, s.snapshot.References)
	return FootnoteSnapshot{
		HTML:       s.snapshot.HTML,
		References: refs,
	}
}

// Apply applies the given edits to the document and returns the resulting
// snapshot.
//
// The edits are all interpreted in the coordinates of the old document; their
// ranges must not overlap. Insertions at the same boundary are a conflict.
// If validation fails, Apply returns an error and the session is left
// unchanged.
func (s *FootnoteSession) Apply(edits []FootnoteEdit) (FootnoteSnapshot, error) {
	if err := validateFootnoteEdits(s.source, edits); err != nil {
		return s.Snapshot(), err
	}

	newSource := applyFootnoteEdits(s.source, edits)
	root, parsed := parseFootnoteRefs(newSource)

	preserved := s.preservedAnchors(edits)
	next := s.nextAnchor
	refs := make([]sessionFootnoteRef, 0, len(parsed))
	for _, ref := range parsed {
		key := anchorKey{start: ref.start, end: ref.end}
		anchor, ok := preserved[key]
		if !ok {
			next++
			anchor = s.anchorFor(next)
		}
		ref.node.AnchorID = anchor
		refs = append(refs, sessionFootnoteRef{
			label:  ref.label,
			anchor: anchor,
			start:  ref.start,
			end:    ref.end,
		})
	}

	htmlOut := renderFootnoteDocument(root, newSource)

	s.source = newSource
	s.refs = refs
	s.nextAnchor = next
	s.snapshot = FootnoteSnapshot{
		HTML:       htmlOut,
		References: referenceInfos(newSource, parsed),
	}
	return s.Snapshot(), nil
}

type anchorKey struct {
	start int
	end   int
}

// preservedAnchors maps the expected range of the new document to the anchor
// id of an existing reference that is not touched by any edit.
func (s *FootnoteSession) preservedAnchors(edits []FootnoteEdit) map[anchorKey]string {
	if len(s.refs) == 0 {
		return nil
	}
	result := make(map[anchorKey]string, len(s.refs))
	for _, ref := range s.refs {
		covered := false
		for _, edit := range edits {
			if edit.Start < ref.end && edit.End > ref.start {
				covered = true
				break
			}
		}
		if covered {
			continue
		}
		key := anchorKey{
			start: mapFootnoteStart(ref.start, edits),
			end:   mapFootnoteEnd(ref.end, edits),
		}
		result[key] = ref.anchor
	}
	return result
}

func (s *FootnoteSession) freshAnchor() string {
	s.nextAnchor++
	return s.anchorFor(s.nextAnchor)
}

func (s *FootnoteSession) anchorFor(seq int64) string {
	return fmt.Sprintf("fnref-%s-%d", s.anchorBase, seq)
}

// mapFootnoteStart maps an old byte offset that is the start of an untouched
// range to its offset in the new document. An insertion exactly at this
// boundary is placed before the range, so it shifts the start.
func mapFootnoteStart(pos int, edits []FootnoteEdit) int {
	result := pos
	for _, edit := range edits {
		if edit.Start <= pos && edit.End <= pos {
			result += len(edit.Text) - (edit.End - edit.Start)
		}
	}
	return result
}

// mapFootnoteEnd maps an old byte offset that is the end of an untouched
// range to its offset in the new document. An insertion exactly at this
// boundary is placed after the range, so it does not shift the end.
func mapFootnoteEnd(pos int, edits []FootnoteEdit) int {
	result := pos
	for _, edit := range edits {
		if edit.Start < pos && edit.End <= pos {
			result += len(edit.Text) - (edit.End - edit.Start)
		}
	}
	return result
}

func referenceInfos(source []byte, refs []parsedFootnoteRef) []FootnoteReferenceInfo {
	infos := make([]FootnoteReferenceInfo, 0, len(refs))
	for _, ref := range refs {
		infos = append(infos, FootnoteReferenceInfo{
			Label:    ref.label,
			AnchorID: ref.node.AnchorID,
			Start:    ref.start,
			End:      ref.end,
		})
	}
	return infos
}

func parseFootnoteRefs(source []byte) (gast.Node, []parsedFootnoteRef) {
	p := parser.New(parser.WithExtensions(NewFootnoteParser()))
	root := p.Parse(source)

	var refs []parsedFootnoteRef
	_ = gast.Walk(root, func(node gast.Node, entering bool) (gast.WalkStatus, error) {
		if !entering {
			return gast.WalkContinue, nil
		}
		ref, ok := node.(*east.FootnoteReference)
		if !ok {
			return gast.WalkContinue, nil
		}
		labelIndex := ref.Label.Index()
		refs = append(refs, parsedFootnoteRef{
			node:  ref,
			label: ref.Label.Str(source),
			start: markerStart(source, labelIndex.Start),
			end:   markerEnd(source, labelIndex.Stop),
		})
		return gast.WalkContinue, nil
	})
	return root, refs
}

func renderFootnoteDocument(root gast.Node, source []byte) string {
	r := html.New(html.WithExtensions(NewFootnoteHTMLRenderer()))
	var buf bytes.Buffer
	if err := r.Render(&buf, source, root); err != nil {
		// The HTML renderer does not report errors for regular documents.
		panic(err)
	}
	return buf.String()
}

// markerStart returns the offset of the '[' of the reference marker whose
// label starts at labelStart.
func markerStart(source []byte, labelStart int) int {
	if labelStart >= 0 && labelStart <= len(source) {
		if candidate := labelStart - 2; candidate >= 0 &&
			candidate+1 < len(source) &&
			source[candidate] == '[' && source[candidate+1] == '^' {
			return candidate
		}
	}
	lo := max(0, labelStart-64)
	for i := min(labelStart-2, len(source)-2); i >= lo; i-- {
		if source[i] == '[' && source[i+1] == '^' {
			return i
		}
	}
	return max(0, labelStart-2)
}

// markerEnd returns the offset just after the ']' of the reference marker
// whose label ends at labelStop.
func markerEnd(source []byte, labelStop int) int {
	if labelStop >= 0 && labelStop < len(source) && source[labelStop] == ']' {
		return labelStop + 1
	}
	i := labelStop
	if i < 0 {
		i = 0
	}
	for ; i < len(source); i++ {
		if source[i] == ']' {
			return i + 1
		}
	}
	return len(source)
}

func validateFootnoteEdits(source []byte, edits []FootnoteEdit) error {
	for i, edit := range edits {
		if edit.Start < 0 || edit.End < 0 || edit.Start > len(source) || edit.End > len(source) {
			return fmt.Errorf("footnote edit %d: range [%d,%d) is out of bounds (source length %d)",
				i, edit.Start, edit.End, len(source))
		}
		if edit.Start > edit.End {
			return fmt.Errorf("footnote edit %d: start %d is greater than end %d",
				i, edit.Start, edit.End)
		}
		if !isRuneStart(source, edit.Start) || !isRuneStart(source, edit.End) {
			return fmt.Errorf("footnote edit %d: range [%d,%d) is not on UTF-8 character boundaries",
				i, edit.Start, edit.End)
		}
	}

	insertions := make(map[int]struct{}, len(edits))
	for i, edit := range edits {
		if edit.Start != edit.End {
			continue
		}
		if _, exists := insertions[edit.Start]; exists {
			return fmt.Errorf("footnote edit %d: multiple insertions at byte offset %d", i, edit.Start)
		}
		insertions[edit.Start] = struct{}{}
	}

	ordered := append([]FootnoteEdit(nil), edits...)
	sort.SliceStable(ordered, func(a, b int) bool {
		if ordered[a].Start != ordered[b].Start {
			return ordered[a].Start < ordered[b].Start
		}
		return ordered[a].End < ordered[b].End
	})
	for i := 1; i < len(ordered); i++ {
		if ordered[i].Start < ordered[i-1].End {
			return fmt.Errorf("footnote edits overlap: [%d,%d) and [%d,%d)",
				ordered[i-1].Start, ordered[i-1].End, ordered[i].Start, ordered[i].End)
		}
	}
	return nil
}

func isRuneStart(source []byte, pos int) bool {
	if pos <= 0 || pos >= len(source) {
		return true
	}
	return utf8.RuneStart(source[pos])
}

func applyFootnoteEdits(source []byte, edits []FootnoteEdit) []byte {
	ordered := append([]FootnoteEdit(nil), edits...)
	sort.SliceStable(ordered, func(a, b int) bool {
		if ordered[a].Start != ordered[b].Start {
			return ordered[a].Start < ordered[b].Start
		}
		return ordered[a].End < ordered[b].End
	})
	var buf bytes.Buffer
	buf.Grow(len(source) + 16)
	last := 0
	for _, edit := range ordered {
		buf.Write(source[last:edit.Start])
		buf.Write(edit.Text)
		last = edit.End
	}
	buf.Write(source[last:])
	return buf.Bytes()
}
