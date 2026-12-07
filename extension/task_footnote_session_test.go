package extension

import (
	"bytes"
	"regexp"
	"strings"
	"testing"

	"github.com/yuin/goldmark/v2/parser"
	"github.com/yuin/goldmark/v2/renderer/html"
)

var (
	testSupRe = regexp.MustCompile(
		`<sup id="([^"]+)"><a href="#([^"]+)" class="footnote-ref" role="doc-noteref">([0-9]+)</a></sup>`)
	testDefRe  = regexp.MustCompile(`<li id="([^"]+)">`)
	testBackRe = regexp.MustCompile(`<a href="#([^"]+)" class="footnote-backref" role="doc-backlink"`)
)

func TestTaskFootnoteSession(t *testing.T) {
	t.Run("ChineseAndEmojiMarkers", testFootnoteChineseAndEmoji)
	t.Run("RepeatedReferencesHaveDistinctIdentity", testFootnoteRepeatedReferences)
	t.Run("DefinitionMoveKeepsReferenceIdentity", testFootnoteDefinitionMove)
	t.Run("FrontInsertionRenumbersAndKeepsAnchors", testFootnoteFrontInsertion)
	t.Run("ReferenceReplacementGetsNewIdentity", testFootnoteReferenceReplacement)
	t.Run("MultipleEditsUseOldCoordinates", testFootnoteMultipleEdits)
	t.Run("BoundaryInsertionAndInnerCoverage", testFootnoteBoundaryInsertion)
	t.Run("ReleasedIdentityIsNotReused", testFootnoteReleasedIdentity)
	t.Run("DefinitionRenameRebindsReference", testFootnoteDefinitionRename)
	t.Run("FailedApplyKeepsSnapshotUsable", testFootnoteFailedApply)
	t.Run("DocumentKeysAndSessionsAreIsolated", testFootnoteIsolation)
	t.Run("LegacyParserAndRendererStayUnchanged", testFootnoteLegacyAPI)
}

func testFootnoteChineseAndEmoji(t *testing.T) {
	source := []byte("中文😀[^甲] 与 [^😀]\n\n[^甲]: 甲的注解\n\n[^😀]: emoji 注解\n")
	session := NewFootnoteSession("中文文档", source)
	snap := session.Snapshot()

	if len(snap.References) != 2 {
		t.Fatalf("expected 2 references, got %d", len(snap.References))
	}
	wantLabels := []string{"甲", "😀"}
	for i, want := range wantLabels {
		ref := snap.References[i]
		if ref.Label != want {
			t.Errorf("reference %d label = %q, want %q", i, ref.Label, want)
		}
		marker := string(source[ref.Start:ref.End])
		if marker != "[^"+want+"]" {
			t.Errorf("reference %d range [%d,%d) = %q, want marker %q",
				i, ref.Start, ref.End, marker, "[^"+want+"]")
		}
		if ref.AnchorID == "" {
			t.Errorf("reference %d has empty anchor", i)
		}
	}
	if snap.References[0].AnchorID == snap.References[1].AnchorID {
		t.Errorf("references with distinct labels share anchor %q", snap.References[0].AnchorID)
	}
	assertFootnoteHTMLConsistent(t, snap.HTML)
	if !strings.Contains(snap.HTML, "甲的注解") || !strings.Contains(snap.HTML, "emoji 注解") {
		t.Errorf("definitions missing from HTML:\n%s", snap.HTML)
	}

	// The reported ranges must be valid UTF-8 boundaries.
	for _, ref := range snap.References {
		if !utf8Boundary(source, ref.Start) || !utf8Boundary(source, ref.End) {
			t.Errorf("reference range [%d,%d) is not on UTF-8 boundaries", ref.Start, ref.End)
		}
	}
}

func testFootnoteRepeatedReferences(t *testing.T) {
	source := []byte("A[^x] B[^x] C[^x]\n\n[^x]: note\n")
	session := NewFootnoteSession("repeat", source)
	snap := session.Snapshot()

	if len(snap.References) != 3 {
		t.Fatalf("expected 3 references, got %d", len(snap.References))
	}
	seen := map[string]bool{}
	for i, ref := range snap.References {
		if ref.Label != "x" {
			t.Errorf("reference %d label = %q, want x", i, ref.Label)
		}
		if seen[ref.AnchorID] {
			t.Errorf("reference %d reuses anchor %q", i, ref.AnchorID)
		}
		seen[ref.AnchorID] = true
		if marker := string(source[ref.Start:ref.End]); marker != "[^x]" {
			t.Errorf("reference %d marker = %q, want [^x]", i, marker)
		}
	}
	assertFootnoteHTMLConsistent(t, snap.HTML)
	if got := strings.Count(snap.HTML, `class="footnote-backref"`); got != 3 {
		t.Errorf("expected 3 backlinks, got %d", got)
	}
}

func testFootnoteDefinitionMove(t *testing.T) {
	source := []byte("First[^b] and [^a].\n\n[^a]: Alpha note.\n\n[^b]: Beta note.\n")
	session := NewFootnoteSession("move", source)
	before := session.Snapshot()
	if len(before.References) != 2 {
		t.Fatalf("expected 2 references, got %d", len(before.References))
	}

	defB := "[^b]: Beta note.\n"
	iB := strings.Index(string(source), defB)
	iA := strings.Index(string(source), "[^a]: Alpha note.")
	if iB < 0 || iA < 0 {
		t.Fatalf("test setup failed: definitions not found")
	}
	next, err := session.Apply([]FootnoteEdit{
		{Start: iA, End: iA, Text: []byte(defB)},
		{Start: iB, End: iB + len(defB), Text: nil},
	})
	if err != nil {
		t.Fatalf("Apply failed: %v", err)
	}

	// References were not covered by either edit, so both keep their identity.
	for i, ref := range next.References {
		if ref.Label != before.References[i].Label {
			t.Errorf("reference order changed: %q at %d", ref.Label, i)
		}
		if ref.AnchorID != before.References[i].AnchorID {
			t.Errorf("definition move changed anchor of [^%s]: %q -> %q",
				ref.Label, before.References[i].AnchorID, ref.AnchorID)
		}
	}
	// Display numbering follows the new first-reference order (b then a).
	assertFootnoteHTMLConsistent(t, next.HTML)
	bBlock := footnoteDefBlock(next.HTML, "fn:1")
	if !strings.Contains(bBlock, "Beta note") {
		t.Errorf("expected Beta note at fn:1, got %q:\n%s", bBlock, next.HTML)
	}
	aBlock := footnoteDefBlock(next.HTML, "fn:2")
	if !strings.Contains(aBlock, "Alpha note") {
		t.Errorf("expected Alpha note at fn:2, got %q:\n%s", aBlock, next.HTML)
	}
}

func testFootnoteFrontInsertion(t *testing.T) {
	source := []byte("A[^x] B[^y]\n\n[^x]: X note.\n\n[^y]: Y note.\n")
	session := NewFootnoteSession("front", source)
	before := session.Snapshot()
	if len(before.References) != 2 {
		t.Fatalf("expected 2 references, got %d", len(before.References))
	}
	oldX, oldY := before.References[0].AnchorID, before.References[1].AnchorID

	next, err := session.Apply([]FootnoteEdit{{Start: 0, End: 0, Text: []byte("Z[^y] ")}})
	if err != nil {
		t.Fatalf("Apply failed: %v", err)
	}
	if len(next.References) != 3 {
		t.Fatalf("expected 3 references, got %d", len(next.References))
	}
	if next.References[1].AnchorID != oldX {
		t.Errorf("existing [^x] lost its anchor: %q -> %q", oldX, next.References[1].AnchorID)
	}
	if next.References[2].AnchorID != oldY {
		t.Errorf("existing [^y] lost its anchor: %q -> %q", oldY, next.References[2].AnchorID)
	}
	if next.References[0].AnchorID == oldX || next.References[0].AnchorID == oldY {
		t.Errorf("new reference reused an existing anchor")
	}

	// Display numbering is recomputed: [^y] now appears first.
	assertFootnoteHTMLConsistent(t, next.HTML)
	if !strings.Contains(next.HTML, `<sup id="`+oldX+`"><a href="#fn:2"`) {
		t.Errorf("[^x] should now display 2:\n%s", next.HTML)
	}
	if !strings.Contains(next.HTML, `<sup id="`+oldY+`"><a href="#fn:1"`) {
		t.Errorf("[^y] should now display 1:\n%s", next.HTML)
	}
	if !strings.Contains(next.HTML, `<li id="fn:1">`) ||
		!strings.Contains(next.HTML, "Y note") {
		t.Errorf("Y note should be the first definition:\n%s", next.HTML)
	}
}

func testFootnoteReferenceReplacement(t *testing.T) {
	source := []byte("A[^x] B[^x]\n\n[^x]: note\n")
	session := NewFootnoteSession("replace", source)
	before := session.Snapshot()
	if len(before.References) != 2 {
		t.Fatalf("expected 2 references, got %d", len(before.References))
	}

	second := before.References[1]
	marker := string(source[second.Start:second.End])
	next, err := session.Apply([]FootnoteEdit{{
		Start: second.Start,
		End:   second.End,
		Text:  []byte(marker), // identical text, still a replacement
	}})
	if err != nil {
		t.Fatalf("Apply failed: %v", err)
	}
	if len(next.References) != 2 {
		t.Fatalf("expected 2 references, got %d", len(next.References))
	}
	if next.References[0].AnchorID != before.References[0].AnchorID {
		t.Errorf("untouched reference lost its anchor")
	}
	if next.References[1].AnchorID == second.AnchorID {
		t.Errorf("replaced reference kept the old anchor %q", second.AnchorID)
	}
	assertFootnoteHTMLConsistent(t, next.HTML)
}

func testFootnoteMultipleEdits(t *testing.T) {
	source := []byte("A[^x] B[^y] C[^x]\n\n[^x]: X note.\n\n[^y]: Y note.\n")
	session := NewFootnoteSession("multi", source)
	before := session.Snapshot()

	// Two edits in old coordinates. The first edit changes length, so a
	// naive implementation that shifted the second range would corrupt it.
	first := before.References[0]
	third := before.References[2]
	next, err := session.Apply([]FootnoteEdit{
		{Start: first.Start, End: first.End, Text: []byte("[^y] z ")},
		{Start: third.Start, End: third.End, Text: []byte("[^y]")},
	})
	if err != nil {
		t.Fatalf("Apply failed: %v", err)
	}
	if len(next.References) != 3 {
		t.Fatalf("expected 3 references, got %d", len(next.References))
	}
	for i, ref := range next.References {
		if ref.Label != "y" {
			t.Errorf("reference %d label = %q, want y", i, ref.Label)
		}
	}
	if next.References[1].AnchorID != before.References[1].AnchorID {
		t.Errorf("untouched middle reference lost its anchor")
	}
	if next.References[0].AnchorID == first.AnchorID || next.References[2].AnchorID == third.AnchorID {
		t.Errorf("replaced references kept their old anchors")
	}
	assertFootnoteHTMLConsistent(t, next.HTML)
}

func testFootnoteBoundaryInsertion(t *testing.T) {
	source := []byte("A[^x]\n\n[^x]: note\n")
	session := NewFootnoteSession("boundary", source)
	before := session.Snapshot()
	ref := before.References[0]
	anchor := ref.AnchorID

	// Insertions exactly at the leading and trailing boundaries do not cover
	// the reference.
	for _, pos := range []int{ref.Start, ref.End} {
		next, err := session.Apply([]FootnoteEdit{{Start: pos, End: pos, Text: nil}})
		if err != nil {
			t.Fatalf("boundary insertion at %d failed: %v", pos, err)
		}
		if len(next.References) != 1 || next.References[0].AnchorID != anchor {
			t.Errorf("boundary insertion at %d replaced the reference identity", pos)
		}
	}

	// An insertion point strictly inside the marker covers it.
	inside := session.Snapshot().References[0].Start + 1
	next, err := session.Apply([]FootnoteEdit{{Start: inside, End: inside, Text: nil}})
	if err != nil {
		t.Fatalf("inner insertion failed: %v", err)
	}
	if len(next.References) != 1 {
		t.Fatalf("expected 1 reference, got %d", len(next.References))
	}
	if next.References[0].AnchorID == anchor {
		t.Errorf("insertion inside the reference kept the old anchor %q", anchor)
	}
	assertFootnoteHTMLConsistent(t, next.HTML)
}

func testFootnoteReleasedIdentity(t *testing.T) {
	source := []byte("A[^x] B[^x]\n\n[^x]: note\n")
	session := NewFootnoteSession("released", source)
	before := session.Snapshot()
	deleted := before.References[1]

	// Delete the second reference marker.
	next, err := session.Apply([]FootnoteEdit{{
		Start: deleted.Start,
		End:   deleted.End,
		Text:  nil,
	}})
	if err != nil {
		t.Fatalf("delete failed: %v", err)
	}
	if len(next.References) != 1 {
		t.Fatalf("expected 1 reference after delete, got %d", len(next.References))
	}
	if next.References[0].AnchorID != before.References[0].AnchorID {
		t.Errorf("remaining reference lost its anchor")
	}

	// Re-enter the deleted marker later; it must get a fresh identity.
	again, err := session.Apply([]FootnoteEdit{{Start: 0, End: 0, Text: []byte("[^x] ")}})
	if err != nil {
		t.Fatalf("reinsert failed: %v", err)
	}
	if len(again.References) != 2 {
		t.Fatalf("expected 2 references after reinsert, got %d", len(again.References))
	}
	reinserted := again.References[0]
	if reinserted.AnchorID == deleted.AnchorID {
		t.Errorf("reinserted reference reused released anchor %q", deleted.AnchorID)
	}
	assertFootnoteHTMLConsistent(t, again.HTML)
}

func testFootnoteDefinitionRename(t *testing.T) {
	source := []byte("See [^new].\n\n[^old]: note\n")
	session := NewFootnoteSession("rename", source)
	before := session.Snapshot()
	if len(before.References) != 0 {
		t.Fatalf("undefined reference should be plain text, got %d references", len(before.References))
	}
	if strings.Contains(before.HTML, `class="footnote-ref"`) {
		t.Errorf("undefined reference should not render a footnote link:\n%s", before.HTML)
	}
	if !strings.Contains(before.HTML, "[^new]") {
		t.Errorf("undefined reference should stay literal text:\n%s", before.HTML)
	}

	labelStart := strings.Index(string(source), "old")
	if labelStart < 0 {
		t.Fatalf("test setup failed")
	}
	next, err := session.Apply([]FootnoteEdit{{
		Start: labelStart,
		End:   labelStart + len("old"),
		Text:  []byte("new"),
	}})
	if err != nil {
		t.Fatalf("rename failed: %v", err)
	}
	if len(next.References) != 1 {
		t.Fatalf("renamed definition should bind [^new], got %d references", len(next.References))
	}
	if next.References[0].Label != "new" {
		t.Errorf("reference label = %q, want new", next.References[0].Label)
	}
	assertFootnoteHTMLConsistent(t, next.HTML)
	if !strings.Contains(next.HTML, "note") || !strings.Contains(next.HTML, `<li id="fn:1">`) {
		t.Errorf("renamed definition missing from output:\n%s", next.HTML)
	}
}

func testFootnoteFailedApply(t *testing.T) {
	source := []byte("中文[^甲] 😀\n\n[^甲]: 注解\n")
	midRune := strings.Index(string(source), "中") + 1

	tests := []struct {
		name  string
		edits []FootnoteEdit
	}{
		{
			name:  "out-of-bounds",
			edits: []FootnoteEdit{{Start: 0, End: len(source) + 1, Text: []byte("x")}},
		},
		{
			name:  "negative-start",
			edits: []FootnoteEdit{{Start: -1, End: 0, Text: nil}},
		},
		{
			name:  "middle-of-rune",
			edits: []FootnoteEdit{{Start: midRune, End: midRune, Text: []byte("x")}},
		},
		{
			name: "overlapping",
			edits: []FootnoteEdit{
				{Start: 0, End: 2, Text: []byte("x")},
				{Start: 1, End: 3, Text: []byte("y")},
			},
		},
		{
			name: "same-boundary-insertions",
			edits: []FootnoteEdit{
				{Start: 0, End: 0, Text: []byte("x")},
				{Start: 0, End: 0, Text: []byte("y")},
			},
		},
		{
			name:  "start-after-end",
			edits: []FootnoteEdit{{Start: 3, End: 1, Text: nil}},
		},
	}
	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			fresh := NewFootnoteSession("errors", source)
			baseline := fresh.Snapshot()
			_, err := fresh.Apply(tc.edits)
			if err == nil {
				t.Fatalf("expected an error for %s", tc.name)
			}
			if err := checkFootnoteSnapshotEqual(fresh.Snapshot(), baseline); err != nil {
				t.Fatalf("snapshot changed after failed Apply: %v", err)
			}
			// The session must remain usable after a failure.
			next, err := fresh.Apply([]FootnoteEdit{{Start: 0, End: 0, Text: []byte("x")}})
			if err != nil {
				t.Fatalf("retry after %s failed: %v", tc.name, err)
			}
			if next.HTML == "" {
				t.Fatalf("retry produced empty HTML")
			}
		})
	}
}

func testFootnoteIsolation(t *testing.T) {
	source := []byte("A[^x]\n\n[^x]: note\n")
	keys := []string{"doc-one", "doc-two"}
	anchors := map[string]map[string]bool{}
	for _, key := range keys {
		session := NewFootnoteSession(key, source)
		snap := session.Snapshot()
		if len(snap.References) != 1 {
			t.Fatalf("expected 1 reference for %q, got %d", key, len(snap.References))
		}
		anchors[key] = map[string]bool{snap.References[0].AnchorID: true}
	}
	if anchors["doc-one"][""] || len(anchors["doc-one"]) == 0 {
		t.Fatalf("invalid anchor set")
	}
	// Anchor sets of distinct documents must be disjoint.
	for a := range anchors["doc-one"] {
		if anchors["doc-two"][a] {
			t.Errorf("distinct document keys share anchor %q", a)
		}
	}

	// Two sessions with the same key are deterministic but do not share state.
	s1 := NewFootnoteSession("shared-key", source)
	s2 := NewFootnoteSession("shared-key", source)
	base1 := s1.Snapshot()
	base2 := s2.Snapshot()
	if err := checkFootnoteSnapshotEqual(base1, base2); err != nil {
		t.Fatalf("same key/source is not deterministic: %v", err)
	}
	if _, err := s1.Apply([]FootnoteEdit{{Start: 0, End: 0, Text: []byte("B[^x] ")}}); err != nil {
		t.Fatalf("Apply on first session failed: %v", err)
	}
	if err := checkFootnoteSnapshotEqual(s2.Snapshot(), base2); err != nil {
		t.Fatalf("second session was mutated by the first: %v", err)
	}
	if got := len(s1.Snapshot().References); got != 2 {
		t.Errorf("first session should have 2 references, got %d", got)
	}
}

func testFootnoteLegacyAPI(t *testing.T) {
	source := []byte("A[^x] B[^x]\n\n[^x]: note\n")
	legacyHTML := renderLegacyFootnoteDocument(t, source)
	for _, want := range []string{`id="fnref:1"`, `href="#fn:1"`, `href="#fnref1:1"`} {
		if !strings.Contains(legacyHTML, want) {
			t.Errorf("legacy output missing %s:\n%s", want, legacyHTML)
		}
	}
	if strings.Contains(legacyHTML, "fnref-") {
		t.Errorf("legacy output must not use session anchors:\n%s", legacyHTML)
	}

	sessionHTML := NewFootnoteSession("legacy", source).Snapshot().HTML
	if strings.Contains(sessionHTML, `id="fnref:1"`) {
		t.Errorf("session output should use stable anchors:\n%s", sessionHTML)
	}
	if !strings.Contains(sessionHTML, `id="fnref-`) {
		t.Errorf("session output missing stable anchors:\n%s", sessionHTML)
	}
}

func renderLegacyFootnoteDocument(t *testing.T, source []byte) string {
	t.Helper()
	p := parser.New(parser.WithExtensions(NewFootnoteParser()))
	root := p.Parse(source)
	r := html.New(html.WithExtensions(NewFootnoteHTMLRenderer()))
	var buf bytes.Buffer
	if err := r.Render(&buf, source, root); err != nil {
		t.Fatalf("legacy render failed: %v", err)
	}
	return buf.String()
}

func assertFootnoteHTMLConsistent(t *testing.T, htmlOut string) {
	t.Helper()
	sups := testSupRe.FindAllStringSubmatch(htmlOut, -1)
	defs := testDefRe.FindAllStringSubmatch(htmlOut, -1)
	backs := testBackRe.FindAllStringSubmatch(htmlOut, -1)

	defIDs := map[string]bool{}
	for _, def := range defs {
		if defIDs[def[1]] {
			t.Errorf("duplicate definition id %q", def[1])
		}
		defIDs[def[1]] = true
	}

	supIDs := map[string]bool{}
	defTargets := map[string]int{}
	for _, sup := range sups {
		id, target, number := sup[1], sup[2], sup[3]
		if supIDs[id] {
			t.Errorf("duplicate reference id %q", id)
		}
		supIDs[id] = true
		if !defIDs[target] {
			t.Errorf("reference href #%s has no matching definition id", target)
		}
		defTargets[target]++
		if want := strings.TrimPrefix(target, "fn:"); want != number {
			t.Errorf("reference %q href number %q != display number %q", id, want, number)
		}
	}
	for id := range defIDs {
		if defTargets[id] == 0 {
			t.Errorf("definition id %q has no references", id)
		}
	}

	backTargets := map[string]int{}
	for _, back := range backs {
		target := back[1]
		if !supIDs[target] {
			t.Errorf("backlink href #%s has no matching reference id", target)
		}
		backTargets[target]++
	}
	if len(backs) != len(sups) {
		t.Errorf("backlink count %d != reference count %d:\n%s", len(backs), len(sups), htmlOut)
	}
	for id := range supIDs {
		if backTargets[id] != 1 {
			t.Errorf("reference %q has %d backlinks, want exactly 1", id, backTargets[id])
		}
	}
}

// footnoteDefBlock returns the HTML of the definition list item with the
// given id, including its closing tag.
func footnoteDefBlock(htmlOut, id string) string {
	start := strings.Index(htmlOut, `<li id="`+id+`">`)
	if start < 0 {
		return ""
	}
	end := strings.Index(htmlOut[start:], "</li>")
	if end < 0 {
		return htmlOut[start:]
	}
	return htmlOut[start : start+end]
}

func checkFootnoteSnapshotEqual(a, b FootnoteSnapshot) error {
	if a.HTML != b.HTML {
		return errorString("HTML differs")
	}
	if len(a.References) != len(b.References) {
		return errorString("reference counts differ")
	}
	for i := range a.References {
		if a.References[i] != b.References[i] {
			return errorString("reference entries differ")
		}
	}
	return nil
}

type errorString string

func (e errorString) Error() string { return string(e) }

func utf8Boundary(source []byte, pos int) bool {
	if pos <= 0 || pos >= len(source) {
		return pos == 0 || pos == len(source)
	}
	return source[pos]&0xC0 != 0x80
}
