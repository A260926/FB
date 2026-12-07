// Command taskdemo demonstrates how a footnote session keeps the DOM identity
// of existing footnote references stable while their display numbers are
// renumbered after an edit.
package main

import (
	"fmt"
	"regexp"
	"strings"

	"github.com/yuin/goldmark/v2/extension"
)

var demoRefRE = regexp.MustCompile(
	`<sup id="([^"]+)"><a href="#([^"]+)" class="footnote-ref" role="doc-noteref">([0-9]+)</a></sup>`)

func main() {
	source := []byte("Alpha[^a] Beta[^b]\n\n[^a]: Alpha note.\n\n[^b]: Beta note.\n")
	session := extension.NewFootnoteSession("task-demo", source)

	fmt.Print("BEFORE\n")
	before := session.Snapshot()
	dump(session, before)

	// Insert a new reference to the second definition at the very beginning.
	beforeA := findRef(before, "a", 0)
	beforeB := findRef(before, "b", 0)

	after, err := session.Apply([]extension.FootnoteEdit{{
		Start: 0,
		End:   0,
		Text:  []byte("New[^b] "),
	}})
	if err != nil {
		panic(err)
	}

	fmt.Print("\nAFTER\n")
	dump(session, after)

	// The edited reference to "b" now appears first, so it displays 1, while
	// the old references keep their anchor ids even though their display
	// numbers changed.
	afterA := findRef(after, "a", 0)
	afterB := findRef(after, "b", 1)

	if afterA.AnchorID != beforeA.AnchorID {
		panic("existing [^a] lost its anchor id")
	}
	if afterB.AnchorID != beforeB.AnchorID {
		panic("existing [^b] lost its anchor id")
	}
	afterADisplay := displayNumber(after.HTML, afterA.AnchorID)
	afterBDisplay := displayNumber(after.HTML, afterB.AnchorID)
	beforeADisplay := displayNumber(before.HTML, beforeA.AnchorID)
	beforeBDisplay := displayNumber(before.HTML, beforeB.AnchorID)
	if afterADisplay != "2" || afterBDisplay != "1" {
		panic(fmt.Sprintf("unexpected renumbering: a=%s b=%s", afterADisplay, afterBDisplay))
	}
	if beforeADisplay != "1" || beforeBDisplay != "2" {
		panic(fmt.Sprintf("unexpected initial numbering: a=%s b=%s", beforeADisplay, beforeBDisplay))
	}
	// The old [^b] marker is now the second occurrence of "b"; it still
	// renders display number 1 because numbering follows the definition's
	// first reference in the new document.
	secondBDisplay := displayNumber(after.HTML, afterB.AnchorID)
	if secondBDisplay != "1" {
		panic(fmt.Sprintf("unexpected display for existing [^b]: %s", secondBDisplay))
	}
	if !consistent(after.HTML) {
		panic("reference hrefs, definition ids, and backlinks are inconsistent")
	}

	fmt.Println("\nOK old anchors preserved; display numbers renumbered a:1->2 b:2->1")
}

type demoRef struct {
	Label    string
	AnchorID string
	Display  int
	Start    int
	End      int
}

func findRef(snapshot extension.FootnoteSnapshot, label string, occurrence int) extension.FootnoteReferenceInfo {
	found := 0
	for _, ref := range snapshot.References {
		if ref.Label != label {
			continue
		}
		if found == occurrence {
			return ref
		}
		found++
	}
	panic("reference not found: " + label)
}

func dump(session *extension.FootnoteSession, snapshot extension.FootnoteSnapshot) {
	for _, ref := range snapshot.References {
		fmt.Printf("  [^%s] anchor=%s display=%s range=[%d,%d)\n",
			ref.Label, ref.AnchorID, displayNumber(snapshot.HTML, ref.AnchorID), ref.Start, ref.End)
	}
}

func displayNumber(htmlOut, anchor string) string {
	m := regexp.MustCompile(`<sup id="` + regexp.QuoteMeta(anchor) +
		`"><a href="#([^"]+)"[^>]*>([0-9]+)</a></sup>`).FindStringSubmatch(htmlOut)
	if m == nil {
		return "?"
	}
	return m[2]
}

// consistent verifies that every reference href points at a rendered
// definition id and that every reference has exactly one backlink.
func consistent(htmlOut string) bool {
	refs := demoRefRE.FindAllStringSubmatch(htmlOut, -1)
	defIDs := map[string]bool{}
	for _, m := range regexp.MustCompile(`<li id="([^"]+)">`).FindAllStringSubmatch(htmlOut, -1) {
		defIDs[m[1]] = true
	}
	backlinks := map[string]int{}
	for _, m := range regexp.MustCompile(
		`<a href="#([^"]+)" class="footnote-backref" role="doc-backlink"`).FindAllStringSubmatch(htmlOut, -1) {
		backlinks[m[1]]++
	}
	seen := map[string]bool{}
	for _, m := range refs {
		if !defIDs[m[2]] || seen[m[1]] || backlinks[m[1]] != 1 {
			return false
		}
		seen[m[1]] = true
	}
	return len(refs) == len(backlinks) && strings.Count(htmlOut, "footnote-ref") == len(refs)
}
