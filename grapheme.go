package termbox

// Grapheme-aware cell storage.
//
// A SetGrapheme write stores one validated extended grapheme cluster together
// with its occupied one or two terminal columns. The registry below tracks
// the ownership of those cells so that legacy SetCell/SetChar/SetFg/SetBg
// calls and direct CellBuffer edits can dissolve or update whole clusters
// instead of leaving half a combining mark or emoji behind.
//
// The width policy is fixed by GRAPHEME_API.md and must stay exactly
// runewidth.Condition{EastAsianWidth: false, StrictEmojiNeutral: true}.

import (
	"errors"
	"unicode/utf8"

	"github.com/clipperhouse/uax29/v2/graphemes"
	"github.com/mattn/go-runewidth"
)

// graphemeWidthCondition is the single width policy used for grapheme writes
// and for the legacy-cell query fallback.
var graphemeWidthCondition = runewidth.Condition{
	EastAsianWidth:     false,
	StrictEmojiNeutral: true,
}

var (
	errGraphemeText    = errors.New("termbox: SetGrapheme: text is not exactly one extended grapheme cluster")
	errGraphemeControl = errors.New("termbox: SetGrapheme: text contains a control character")
	errGraphemeWidth   = errors.New("termbox: SetGrapheme: cluster width must be 1 or 2 columns")
	errGraphemeBounds  = errors.New("termbox: SetGrapheme: coordinates are outside the buffer")
	errGraphemeEdge    = errors.New("termbox: SetGrapheme: width-2 cluster does not fit in the last column")
)

// graphemeSpan is one owned cluster. The head cell is at (x, y) and exposes
// the cluster's first rune. A width-2 cluster also owns the cell at (x+1, y),
// whose visible Cell is {Ch: 0, Fg: fg, Bg: bg}.
type graphemeSpan struct {
	x       int
	y       int
	text    string
	width   int
	head    Cell // last state synchronized through the grapheme API
	tail    Cell // last synchronized tail cell (width == 2 only)
	hasTail bool
}

// graphemeSpans is keyed by the head coordinate [x, y].
var graphemeSpans = map[[2]int]*graphemeSpan{}

// graphemeFrame is the complete previous-frame signature of a span. The
// terminal diff compares text, width and attributes, so a change such as
// é -> è is emitted even though the head rune and colors match.
var graphemeFront = map[[2]int]graphemeFrame{}

type graphemeFrame struct {
	text  string
	width int
	fg    Attribute
	bg    Attribute
}

// validateGraphemeText applies the GRAPHEME_API.md input rules and returns the
// fixed-policy width (always 1 or 2 for accepted text).
func validateGraphemeText(text string) (int, error) {
	if text == "" || !utf8.ValidString(text) {
		return 0, errGraphemeText
	}
	for _, r := range text {
		if r < 0x20 || r == 0x7f || (r >= 0x80 && r <= 0x9f) {
			return 0, errGraphemeControl
		}
	}

	it := graphemes.FromString(text)
	clusters := 0
	for it.Next() {
		clusters++
	}
	if clusters != 1 {
		return 0, errGraphemeText
	}

	width := graphemeWidthCondition.StringWidth(text)
	if width != 1 && width != 2 {
		return 0, errGraphemeWidth
	}
	return width, nil
}

func graphemeIndex(x, y int) int {
	return y*back_buffer.width + x
}

func graphemeKey(x, y int) [2]int {
	return [2]int{x, y}
}

// spanAtHead returns the span whose head is exactly at (x, y).
func spanAtHead(x, y int) *graphemeSpan {
	return graphemeSpans[graphemeKey(x, y)]
}

// spanOwningCell returns the span whose footprint contains (x, y), including
// a width-2 tail.
func spanOwningCell(x, y int) *graphemeSpan {
	for _, sp := range graphemeSpans {
		if sp.y != y {
			continue
		}
		if x == sp.x || (sp.width == 2 && x == sp.x+1) {
			return sp
		}
	}
	return nil
}

// spanIntersectsFootprint returns every span on row y occupying any column in
// the half-open range [x, x+width).
func spansIntersectingFootprint(x, y, width int) []*graphemeSpan {
	var found []*graphemeSpan
	for _, sp := range graphemeSpans {
		if sp.y != y {
			continue
		}
		if x < sp.x+sp.width && sp.x < x+width {
			found = append(found, sp)
		}
	}
	return found
}

// resetGraphemeState drops all ownership and frame state. Called by Init.
func resetGraphemeState() {
	graphemeSpans = make(map[[2]int]*graphemeSpan)
	graphemeFront = make(map[[2]int]graphemeFrame)
}

// clearGraphemeSpans removes every span. Called by Clear; the front frame
// signatures are pruned by the next Flush against the empty registry.
func clearGraphemeSpans() {
	graphemeSpans = make(map[[2]int]*graphemeSpan)
}

// resetGraphemeFront forces every live span to be repainted on the next
// frame. Called by Sync, which clears front_buffer and the terminal.
func resetGraphemeFront() {
	graphemeFront = make(map[[2]int]graphemeFrame)
}

// blankSpanMembers turns every owned cell of an intact span into a space
// while retaining each cell's existing attributes. The span is removed by the
// caller.
func blankSpanMembers(sp *graphemeSpan) {
	i := graphemeIndex(sp.x, sp.y)
	if i >= 0 && i < len(back_buffer.cells) {
		back_buffer.cells[i].Ch = ' '
	}
	if sp.hasTail {
		t := i + 1
		if t < len(back_buffer.cells) {
			back_buffer.cells[t].Ch = ' '
		}
	}
}

// reconcileGraphemeEdits detects spans whose exposed cells were changed by a
// direct CellBuffer edit since the last synchronized state. A dirty span is
// dissolved: cells that differ from the snapshot are kept exactly as written
// (the plugin's edits), while unedited members become spaces with their
// retained attributes. Assigning an identical Cell compares equal and is a
// no-op.
func reconcileGraphemeEdits() {
	for key, sp := range graphemeSpans {
		i := sp.y*back_buffer.width + sp.x
		if i < 0 || i >= len(back_buffer.cells) {
			delete(graphemeSpans, key)
			continue
		}
		head := back_buffer.cells[i]
		dirty := head != sp.head
		if sp.hasTail {
			t := i + 1
			if t >= len(back_buffer.cells) {
				dirty = true
			} else if back_buffer.cells[t] != sp.tail {
				dirty = true
			}
		}
		if !dirty {
			continue
		}

		// Dissolve the span. Edited members (those differing from the
		// snapshot) are left untouched; the rest are cleared to spaces.
		if head == sp.head {
			back_buffer.cells[i].Ch = ' '
		}
		if sp.hasTail {
			t := i + 1
			if t < len(back_buffer.cells) && back_buffer.cells[t] == sp.tail {
				back_buffer.cells[t].Ch = ' '
			}
		}
		delete(graphemeSpans, key)
	}
}

// graphemeHandleResize maintains ownership across a buffer resize that has
// already copied surviving cells into a buffer of width newW/height newH.
// Complete spans inside the surviving rectangle are preserved; a span whose
// tail (or head) falls outside is removed entirely and its surviving cells
// become spaces. It is never resurrected by a later grow.
func graphemeHandleResize(newW, newH int) {
	for key, sp := range graphemeSpans {
		headInside := sp.x >= 0 && sp.y >= 0 && sp.x < newW && sp.y < newH
		tailInside := !sp.hasTail || (sp.x+1 < newW && sp.y < newH)
		if headInside && tailInside {
			continue
		}

		delete(graphemeSpans, key)
		if headInside {
			i := sp.y*newW + sp.x
			if i >= 0 && i < len(back_buffer.cells) {
				back_buffer.cells[i].Ch = ' '
			}
		}
		if sp.hasTail && sp.y < newH && sp.x+1 < newW {
			t := sp.y*newW + sp.x + 1
			if t >= 0 && t < len(back_buffer.cells) {
				back_buffer.cells[t].Ch = ' '
			}
		}
	}
	// front_buffer was cleared by the resize path; force a full repaint.
	resetGraphemeFront()
}

// SetGrapheme writes exactly one extended grapheme cluster at (x, y) together
// with its width (one or two columns). A width-2 cluster owns (x, y) and
// (x+1, y); the tail cell is stored as {Ch: 0, Fg: fg, Bg: bg}.
//
// Invalid text, control characters, out-of-range coordinates and a width-2
// write whose tail would leave the buffer are rejected; a rejected call leaves
// every cell and all cluster metadata unchanged.
func SetGrapheme(x, y int, text string, fg, bg Attribute) error {
	if x < 0 || y < 0 || x >= back_buffer.width || y >= back_buffer.height {
		return errGraphemeBounds
	}
	width, err := validateGraphemeText(text)
	if err != nil {
		return err
	}
	if width == 2 && x+1 >= back_buffer.width {
		return errGraphemeEdge
	}

	// Resolve any direct buffer edits before touching ownership.
	reconcileGraphemeEdits()

	// The new footprint dissolves every existing span it touches, including
	// the span currently at the same head coordinate.
	for _, sp := range spansIntersectingFootprint(x, y, width) {
		blankSpanMembers(sp)
		delete(graphemeSpans, graphemeKey(sp.x, sp.y))
	}

	firstRune, _ := utf8.DecodeRuneInString(text)
	i := graphemeIndex(x, y)
	back_buffer.cells[i] = Cell{Ch: firstRune, Fg: fg, Bg: bg}

	sp := &graphemeSpan{
		x:     x,
		y:     y,
		text:  text,
		width: width,
		head:  back_buffer.cells[i],
	}
	if width == 2 {
		t := i + 1
		back_buffer.cells[t] = Cell{Ch: 0, Fg: fg, Bg: bg}
		sp.tail = back_buffer.cells[t]
		sp.hasTail = true
	}
	graphemeSpans[graphemeKey(x, y)] = sp
	return nil
}

// GetGrapheme returns the complete cluster text and occupied width for a
// grapheme head. On a width-2 tail it returns ("", 0). Ordinary legacy cells
// are reported with the renderer's rune-width policy; coordinates outside the
// buffer return ("", 0).
func GetGrapheme(x, y int) (string, int) {
	if x < 0 || y < 0 || x >= back_buffer.width || y >= back_buffer.height {
		return "", 0
	}

	// A Getter is one of the reconciliation trigger points.
	reconcileGraphemeEdits()

	if sp := spanAtHead(x, y); sp != nil {
		return sp.text, sp.width
	}
	if sp := spanOwningCell(x, y); sp != nil {
		// The coordinate is a owned tail cell.
		return "", 0
	}

	c := back_buffer.cells[graphemeIndex(x, y)]
	return legacyCellGrapheme(c)
}

// legacyCellGrapheme applies the existing Flush rune-width policy to a cell
// that is not part of a tracked cluster.
func legacyCellGrapheme(c Cell) (string, int) {
	if c.Ch == 0 || c.Ch < 0x20 || c.Ch == 0x7f || (c.Ch >= 0x80 && c.Ch <= 0x9f) {
		return "", 0
	}
	w := runewidth.RuneWidth(c.Ch)
	if w == 0 {
		// A lone zero-width mark has no visible column.
		return "", 0
	}
	if w == 2 && runewidth.IsAmbiguousWidth(c.Ch) {
		w = 1
	}
	return string(c.Ch), w
}

// graphemeLegacySetCell is the grapheme-aware implementation behind the POSIX
// SetCell entry. An explicit legacy write always demotes every touched cluster
// to ordinary cells, even when the supplied head rune equals the cluster's
// first rune.
func graphemeLegacySetCell(x, y int, ch rune, fg, bg Attribute) {
	if x < 0 || x >= back_buffer.width || y < 0 || y >= back_buffer.height {
		return
	}
	reconcileGraphemeEdits()
	if sp := spanOwningCell(x, y); sp != nil {
		blankSpanMembers(sp)
		delete(graphemeSpans, graphemeKey(sp.x, sp.y))
	}
	back_buffer.cells[graphemeIndex(x, y)] = Cell{Ch: ch, Fg: fg, Bg: bg}
}

// graphemeLegacySetChar is the grapheme-aware implementation behind SetChar.
func graphemeLegacySetChar(x, y int, ch rune) {
	if x < 0 || x >= back_buffer.width || y < 0 || y >= back_buffer.height {
		return
	}
	reconcileGraphemeEdits()
	if sp := spanOwningCell(x, y); sp != nil {
		blankSpanMembers(sp)
		delete(graphemeSpans, graphemeKey(sp.x, sp.y))
	}
	back_buffer.cells[graphemeIndex(x, y)].Ch = ch
}

// graphemeLegacySetFg applies a foreground change to the whole cluster when
// the coordinate belongs to one; otherwise it updates the single legacy cell.
func graphemeLegacySetFg(x, y int, fg Attribute) {
	if x < 0 || x >= back_buffer.width || y < 0 || y >= back_buffer.height {
		return
	}
	reconcileGraphemeEdits()
	if sp := spanOwningCell(x, y); sp != nil {
		i := graphemeIndex(sp.x, sp.y)
		back_buffer.cells[i].Fg = fg
		sp.head.Fg = fg
		if sp.hasTail {
			t := i + 1
			back_buffer.cells[t].Fg = fg
			sp.tail.Fg = fg
		}
		return
	}
	back_buffer.cells[graphemeIndex(x, y)].Fg = fg
}

// graphemeLegacySetBg is the background counterpart of SetFg.
func graphemeLegacySetBg(x, y int, bg Attribute) {
	if x < 0 || x >= back_buffer.width || y < 0 || y >= back_buffer.height {
		return
	}
	reconcileGraphemeEdits()
	if sp := spanOwningCell(x, y); sp != nil {
		i := graphemeIndex(sp.x, sp.y)
		back_buffer.cells[i].Bg = bg
		sp.head.Bg = bg
		if sp.hasTail {
			t := i + 1
			back_buffer.cells[t].Bg = bg
			sp.tail.Bg = bg
		}
		return
	}
	back_buffer.cells[graphemeIndex(x, y)].Bg = bg
}
