//go:build !windows
// +build !windows

package termbox

import (
	"bytes"
	"os"
	"strings"
	"testing"

	"github.com/nsf/termbox-go/task_support/taskcheck"
)

// This file contains the required grapheme behavior groups. They run against
// a deterministic in-memory 80x24 buffer and never call Init, so they are
// independent of a TTY and safe to run under the plain `go test ./...`
// invocation in tools/run.mjs baseline. The PTY-level production consumer
// (zz_task_consumer_test.go, copied by the runner) exercises Init/Flush on a
// real terminal.

const (
	gtestW = 80
	gtestH = 24

	gAcute = "é"                    // é: e + combining acute
	gGrave = "è"                    // è: e + combining grave
	gEmoji = "\U0001F469‍\U0001F4BB" // 👩‍💻
	gCJK   = "陈"                     // 陈, width 2 under the fixed policy
	gFlag  = "\U0001F1EF\U0001F1F5"  // 🇯🇵, width 1 under the fixed policy
)

// installGraphemeTestEnv swaps in a fresh 80x24 buffer and grapheme registry
// and saves/restores every terminal global the render path touches.
func installGraphemeTestEnv(t *testing.T) func() {
	t.Helper()

	oldBack, oldFront := back_buffer, front_buffer
	oldSpans, oldFrontMap := graphemeSpans, graphemeFront
	oldFuncs := funcs
	oldOut := out
	oldOutfd := outfd
	oldLastfg, oldLastbg := lastfg, lastbg
	oldLastx, oldLasty := lastx, lasty
	oldCursorX, oldCursorY := cursor_x, cursor_y
	oldFg, oldBg := foreground, background
	oldTermw, oldTermh := termw, termh
	oldMode := output_mode
	oldOutbuf := outbuf

	back_buffer = cellbuf{}
	back_buffer.init(gtestW, gtestH)
	back_buffer.clear()
	front_buffer = cellbuf{}
	front_buffer.init(gtestW, gtestH)
	front_buffer.clear()
	graphemeSpans = map[[2]int]*graphemeSpan{}
	graphemeFront = map[[2]int]graphemeFrame{}
	funcs = xterm_funcs
	out = nil
	// A bad fd makes get_term_size report 0x0 without touching a real tty;
	// termw/termh start at 0 so update_size_maybe stays a no-op.
	outfd = ^uintptr(0)
	lastfg, lastbg = attr_invalid, attr_invalid
	lastx, lasty = coord_invalid, coord_invalid
	cursor_x, cursor_y = cursor_hidden, cursor_hidden
	foreground, background = ColorDefault, ColorDefault
	termw, termh = 0, 0
	output_mode = OutputNormal
	outbuf = bytes.Buffer{}

	return func() {
		back_buffer = oldBack
		front_buffer = oldFront
		graphemeSpans = oldSpans
		graphemeFront = oldFrontMap
		funcs = oldFuncs
		out = oldOut
		outfd = oldOutfd
		lastfg, lastbg = oldLastfg, oldLastbg
		lastx, lasty = oldLastx, oldLasty
		cursor_x, cursor_y = oldCursorX, oldCursorY
		foreground, background = oldFg, oldBg
		termw, termh = oldTermw, oldTermh
		output_mode = oldMode
		outbuf = oldOutbuf
	}
}

// TestGraphemeOwnership covers the head/tail cell contract, the fixed width
// policy, overlap at both ends, one new wide cluster replacing two old spans,
// whole-span attribute updates and the complete error boundary.
func TestGraphemeOwnership(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		restore := installGraphemeTestEnv(t)
		defer restore()

		check := func(ok bool, msg string, args ...any) { c.Check(ok, msg, args...) }

		// --- Basic head/tail contract -------------------------------------
		check(SetGrapheme(2, 2, gAcute, ColorYellow, ColorDefault) == nil, "set combining cluster")
		s, w := GetGrapheme(2, 2)
		check(s == gAcute && w == 1, "combining head returns complete text/width, got %q/%d", s, w)
		hc := GetCell(2, 2)
		check(hc.Ch == 'e' && hc.Fg == ColorYellow && hc.Bg == ColorDefault,
			"head Cell exposes first rune and supplied attributes, got %+v", hc)

		check(SetGrapheme(10, 2, gEmoji, ColorWhite, ColorDefault) == nil, "set wide ZWJ cluster")
		s, w = GetGrapheme(10, 2)
		check(s == gEmoji && w == 2, "wide head returns full cluster/width 2, got %q/%d", s, w)
		ts, tw := GetGrapheme(11, 2)
		check(ts == "" && tw == 0, "wide tail query returns \"\"/0, got %q/%d", ts, tw)
		tc := GetCell(11, 2)
		check(tc.Ch == 0 && tc.Fg == ColorWhite && tc.Bg == ColorDefault,
			"tail Cell is {Ch:0, Fg, Bg}, got %+v", tc)

		// --- Fixed width policy -------------------------------------------
		check(SetGrapheme(20, 4, gCJK, ColorWhite, ColorDefault) == nil, "set CJK cluster")
		_, cw := GetGrapheme(20, 4)
		check(cw == 2, "CJK width is 2 under the fixed policy, got %d", cw)
		check(SetGrapheme(30, 4, gFlag, ColorWhite, ColorDefault) == nil, "set regional-indicator flag")
		_, fw := GetGrapheme(30, 4)
		check(fw == 1, "flag width follows first non-zero rune policy (1), got %d", fw)

		// --- Overlap at both ends: new wide cluster covers the tail of an
		// old wide span (20..21) and the head of an old narrow span (22). ---
		check(SetGrapheme(20, 5, gCJK, ColorGreen, ColorDefault) == nil, "old wide span at (20,5)")
		check(SetGrapheme(22, 5, "Z", ColorRed, ColorDefault) == nil, "old narrow span at (22,5)")
		check(SetGrapheme(21, 5, gEmoji, ColorWhite, ColorDefault) == nil, "new wide overlaps both old spans")
		s, w = GetGrapheme(20, 5)
		check(s == " " && w == 1, "overlapped old wide head survives as space, got %q/%d", s, w)
		s, w = GetGrapheme(21, 5)
		check(s == gEmoji && w == 2, "new wide owns head (21,5), got %q/%d", s, w)
		s, w = GetGrapheme(22, 5)
		check(s == "" && w == 0, "new wide owns tail (22,5), got %q/%d", s, w)
		check(GetCell(20, 5).Ch == ' ', "no half of the old wide cluster remains at col 20")
		check(GetCell(22, 5).Ch == 0, "old narrow cell at col 22 is the new tail marker")
		check(GetCell(20, 5).Fg == ColorGreen, "blanked old member retains its own attribute")

		// --- One new wide cluster replaces two distinct old narrow spans. -
		check(SetGrapheme(30, 6, "A", ColorWhite, ColorDefault) == nil, "old narrow A at (30,6)")
		check(SetGrapheme(31, 6, "B", ColorWhite, ColorDefault) == nil, "old narrow B at (31,6)")
		check(SetGrapheme(30, 6, gCJK, ColorCyan, ColorDefault) == nil, "new wide CJK covers A and B")
		s, w = GetGrapheme(30, 6)
		check(s == gCJK && w == 2, "replacement head is the new wide cluster, got %q/%d", s, w)
		ts, tw = GetGrapheme(31, 6)
		check(ts == "" && tw == 0, "col 31 is the replacement tail, got %q/%d", ts, tw)
		check(GetCell(30, 6).Ch == '陈' && GetCell(31, 6).Ch == 0, "replacement cells have head rune and zero tail")
		check(SetGrapheme(33, 6, "Q", ColorWhite, ColorDefault) == nil, "adjacent cluster Q")
		s, _ = GetGrapheme(33, 6)
		check(s == "Q", "adjacent cluster outside the footprint survives, got %q", s)

		// --- A narrow write starting on an old wide tail dissolves it. ----
		check(SetGrapheme(40, 7, gCJK, ColorWhite, ColorDefault) == nil, "old wide at (40,7)")
		check(SetGrapheme(41, 7, "X", ColorBlue, ColorDefault) == nil, "narrow write on old tail")
		s, w = GetGrapheme(40, 7)
		check(s == " " && w == 1, "old wide head blanked after tail overwrite, got %q/%d", s, w)
		s, w = GetGrapheme(41, 7)
		check(s == "X" && w == 1, "tail position becomes ordinary X cluster, got %q/%d", s, w)

		// --- Whole-span attribute updates --------------------------------
		check(SetGrapheme(50, 8, gEmoji, ColorWhite, ColorDefault) == nil, "attribute target cluster")
		SetFg(51, 8, ColorRed) // applied to the tail coordinate
		check(GetCell(50, 8).Fg == ColorRed && GetCell(51, 8).Fg == ColorRed,
			"SetFg on tail recolors the whole span")
		s, w = GetGrapheme(50, 8)
		check(s == gEmoji && w == 2, "SetFg does not discard cluster text, got %q/%d", s, w)
		SetBg(50, 8, ColorBlue) // applied to the head coordinate
		check(GetCell(50, 8).Bg == ColorBlue && GetCell(51, 8).Bg == ColorBlue,
			"SetBg on head recolors the whole span")
		check(GetCell(51, 8).Fg == ColorRed, "SetBg preserves the whole-span foreground")

		// --- Error boundary: every rejected write is atomic ---------------
		bad := []string{"", "ab", gAcute + "x", "\x1b", "\n", "\r", "\t",
			"́", "\x7f", "\u0085", string([]byte{0xff}), "é"[:0] + "\xff"}
		for _, b := range bad {
			err := SetGrapheme(2, 2, b, ColorRed, ColorBlue)
			check(err != nil, "invalid text %q must error", b)
			s, w := GetGrapheme(2, 2)
			check(s == gAcute && w == 1, "state unchanged after rejected write %q (got %q/%d)", b, s, w)
		}
		check(SetGrapheme(-1, 0, "A", ColorWhite, ColorDefault) != nil, "negative x errors")
		check(SetGrapheme(gtestW, 0, "A", ColorWhite, ColorDefault) != nil, "x == width errors")
		check(SetGrapheme(0, gtestH, "A", ColorWhite, ColorDefault) != nil, "y == height errors")
		check(SetGrapheme(79, 0, gEmoji, ColorWhite, ColorDefault) != nil, "width-2 in last column errors")
		s, w = GetGrapheme(79, 0)
		check(s == " " && w == 1, "rejected edge write leaves the last cell as space, got %q/%d", s, w)
		check(SetGrapheme(78, 0, gEmoji, ColorWhite, ColorDefault) == nil, "width-2 at column 78 fits exactly")
		s, w = GetGrapheme(78, 0)
		check(s == gEmoji && w == 2, "fitting edge cluster stored, got %q/%d", s, w)

		// A rejected write elsewhere must not disturb an unrelated span.
		before := GetCell(10, 2)
		check(SetGrapheme(79, 1, gCJK, ColorRed, ColorBlue) != nil, "second edge rejection")
		after := GetCell(10, 2)
		check(before == after, "rejected write leaves unrelated cells untouched")
	})
}

// TestGraphemeCompatibility covers interleaving with the legacy entries,
// explicit same-rune legacy setters, direct CellBuffer edits and the frame
// diff's full-text comparison.
func TestGraphemeCompatibility(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		restore := installGraphemeTestEnv(t)
		defer restore()

		check := func(ok bool, msg string, args ...any) { c.Check(ok, msg, args...) }
		W := back_buffer.width

		// --- Explicit legacy SetCell demotes a cluster even when the same
		// head rune is written back. ---------------------------------------
		check(SetGrapheme(5, 10, gAcute, ColorYellow, ColorDefault) == nil, "cluster for SetCell demotion")
		SetCell(5, 10, 'e', ColorRed, ColorBlue)
		cell := GetCell(5, 10)
		check(cell == (Cell{Ch: 'e', Fg: ColorRed, Bg: ColorBlue}), "SetCell replaces the cell wholesale, got %+v", cell)
		s, w := GetGrapheme(5, 10)
		check(s == "e" && w == 1, "same head rune via SetCell is now an ordinary cell, got %q/%d", s, w)
		check(spanAtHead(5, 10) == nil, "registry span removed by explicit SetCell")

		// --- SetChar with the identical first rune also demotes. ----------
		check(SetGrapheme(6, 10, gAcute, ColorWhite, ColorDefault) == nil, "cluster for SetChar demotion")
		SetChar(6, 10, 'e')
		s, w = GetGrapheme(6, 10)
		check(s == "e" && w == 1, "same-rune SetChar returns ordinary rune, got %q/%d", s, w)
		check(GetCell(6, 10).Fg == ColorWhite && GetCell(6, 10).Bg == ColorDefault,
			"SetChar preserves the cell attributes")

		// --- Out-of-bounds legacy operations keep their no-op behavior. ---
		SetCell(-1, 1, 'X', ColorWhite, ColorDefault)
		SetCell(gtestW, 1, 'X', ColorWhite, ColorDefault)
		SetChar(0, gtestH, 'X')
		SetFg(-5, 0, ColorRed)
		SetBg(0, gtestH-1+1, ColorBlue)
		check(GetCell(0, 0).Ch == ' ', "OOB legacy writes do not touch the buffer")
		check(GetCell(0, gtestH-1).Ch == ' ', "OOB y legacy writes do not touch the buffer")

		// --- Direct CellBuffer edit of a tail is reconciled on Get. -------
		check(SetGrapheme(2, 1, gEmoji, ColorWhite, ColorDefault) == nil, "span with editable tail")
		buf := CellBuffer()
		tailIdx := 1*W + 3 // head at (2,1) -> index W+2, tail W+3
		buf[tailIdx].Ch = 'R'
		check(GetCell(3, 1).Ch == 'R', "GetCell exposes the raw buffer edit")
		check(spanAtHead(2, 1) != nil, "GetCell alone does not reconcile direct edits")
		s, w = GetGrapheme(2, 1)
		check(s == " " && w == 1, "reconciled unedited head becomes space, got %q/%d", s, w)
		s, w = GetGrapheme(3, 1)
		check(s == "R" && w == 1, "edited tail cell is kept exactly as written, got %q/%d", s, w)
		check(spanAtHead(2, 1) == nil, "dirty span dissolved after GetGrapheme")

		// --- Assigning an identical Cell is indistinguishable from no edit.
		check(SetGrapheme(10, 1, gEmoji, ColorGreen, ColorDefault) == nil, "span for identical-assignment check")
		headIdx := 1*W + 10
		buf[headIdx] = GetCell(10, 1)
		buf[headIdx+1] = GetCell(11, 1)
		s, w = GetGrapheme(10, 1)
		check(s == gEmoji && w == 2, "identical Cell assignments leave the span intact, got %q/%d", s, w)

		// --- Direct head edit keeps the edit; the unedited tail blanks. ---
		check(SetGrapheme(20, 1, gEmoji, ColorWhite, ColorDefault) == nil, "span for head-edit reconciliation")
		hIdx := 1*W + 20
		buf[hIdx].Ch = 'Z'
		s, w = GetGrapheme(20, 1)
		check(s == "Z" && w == 1, "edited head kept as ordinary Z, got %q/%d", s, w)
		s, w = GetGrapheme(21, 1)
		check(s == " " && w == 1, "unedited tail becomes a space, got %q/%d", s, w)
		check(GetCell(21, 1).Fg == ColorWhite, "blanked tail retains its attributes")
		check(GetCell(21, 1).Ch == ' ', "tail cell value is space after reconciliation")

		// --- Direct edits outside a span remain ordinary legacy cells. ----
		buf[5*W+5].Ch = 'P'
		s, w = GetGrapheme(5, 5)
		check(s == "P" && w == 1, "plain direct buffer edit is an ordinary cell, got %q/%d", s, w)

		// --- Frame diff compares full text: é -> è must be emitted. -------
		outbuf.Reset()
		check(SetGrapheme(0, 0, gAcute, ColorWhite, ColorDefault) == nil, "acute frame")
		renderGraphemeFrame()
		firstFrame := outbuf.String()
		check(strings.Contains(firstFrame, gAcute), "first frame emits complete e+combining-acute bytes")
		outbuf.Reset()
		renderGraphemeFrame()
		check(outbuf.Len() == 0, "unchanged second frame writes zero bytes")

		check(SetGrapheme(0, 0, gGrave, ColorWhite, ColorDefault) == nil, "grave replacement")
		outbuf.Reset()
		renderGraphemeFrame()
		changedFrame := outbuf.String()
		check(strings.Contains(changedFrame, gGrave), "combining-only change emits e+combining-grave bytes")
		check(!strings.Contains(changedFrame, gAcute), "old combining bytes are not part of the replacement frame")

		// --- Replacing a wide cluster with a narrow one erases the old
		// tail footprint through the legacy cell diff. --------------------
		outbuf.Reset()
		check(SetGrapheme(40, 0, gCJK, ColorWhite, ColorDefault) == nil, "old wide for erase check")
		renderGraphemeFrame()
		check(front_buffer.cells[40].Ch == '陈' && front_buffer.cells[41].Ch == 0,
			"wide frame copied into front buffer")
		check(SetGrapheme(40, 0, "A", ColorWhite, ColorDefault) == nil, "narrow replacement")
		outbuf.Reset()
		renderGraphemeFrame()
		eraseFrame := outbuf.String()
		check(strings.Contains(eraseFrame, "A"), "replacement head emitted")
		check(front_buffer.cells[41].Ch == ' ', "obsolete tail footprint reconciled to a space in front")
		check(strings.Contains(eraseFrame, " "), "erase frame emits the blanked old tail column")

		// --- Old and new writes interleaved on adjacent rows keep state. --
		SetCell(0, 12, 'L', ColorWhite, ColorDefault)
		check(SetGrapheme(0, 13, gAcute, ColorCyan, ColorDefault) == nil, "grapheme after legacy on next row")
		SetChar(2, 13, 'x') // touches nothing? (0,13) span is at x=0 only width1; (2,13) free
		SetGrapheme(5, 12, gEmoji, ColorYellow, ColorDefault)
		check(GetCell(0, 12).Ch == 'L', "legacy cell on adjacent row survives")
		s, w = GetGrapheme(0, 13)
		check(s == gAcute && w == 1, "grapheme on adjacent row intact")
		s, w = GetGrapheme(5, 12)
		check(s == gEmoji && w == 2, "wide grapheme interleaved with legacy row intact")
	})
}

// TestGraphemeLifecycle covers Clear, resize shrink/grow ownership semantics
// and Sync's complete repaint. The real ioctl resize path is additionally
// exercised by the fixed PTY consumer.
func TestGraphemeLifecycle(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		restore := installGraphemeTestEnv(t)
		defer restore()

		check := func(ok bool, msg string, args ...any) { c.Check(ok, msg, args...) }

		// --- Clear removes all spans and resets cells ---------------------
		check(SetGrapheme(0, 0, gAcute, ColorWhite, ColorDefault) == nil, "span before clear 1")
		check(SetGrapheme(10, 1, gEmoji, ColorWhite, ColorDefault) == nil, "span before clear 2")
		check(SetGrapheme(20, 2, gCJK, ColorGreen, ColorDefault) == nil, "span before clear 3")
		check(len(graphemeSpans) == 3, "three spans registered, got %d", len(graphemeSpans))
		check(Clear(ColorRed, ColorBlue) == nil, "Clear succeeds without a terminal")
		check(len(graphemeSpans) == 0, "Clear removes all cluster metadata")
		s, w := GetGrapheme(0, 0)
		check(s == " " && w == 1, "cleared head reports space, got %q/%d", s, w)
		s, w = GetGrapheme(10, 1)
		check(s == " " && w == 1, "cleared wide head reports space, got %q/%d", s, w)
		check(GetCell(20, 2).Fg == ColorRed && GetCell(20, 2).Bg == ColorBlue,
			"Clear applies the new default attributes to cells")
		check(back_buffer.width == gtestW && back_buffer.height == gtestH,
			"size probe with no winsize does not shrink the manual buffer")

		// --- Shrink cutting a wide tail removes the whole span; surviving
		// head becomes a space; growing later does not resurrect it. ------
		check(SetGrapheme(78, 3, gEmoji, ColorWhite, ColorDefault) == nil, "wide span at right edge")
		check(SetGrapheme(10, 5, gCJK, ColorWhite, ColorDefault) == nil, "interior wide span")
		back_buffer.resize(79, gtestH)
		graphemeHandleResize(79, gtestH)
		check(spanAtHead(78, 3) == nil, "tail-cut span removed when width shrinks to 79")
		s, w = GetGrapheme(78, 3)
		check(s == " " && w == 1, "surviving head of removed span is a space, got %q/%d", s, w)
		s, w = GetGrapheme(10, 5)
		check(s == gCJK && w == 2, "complete interior span preserved by resize, got %q/%d", s, w)

		back_buffer.resize(gtestW, gtestH)
		graphemeHandleResize(gtestW, gtestH)
		check(spanAtHead(78, 3) == nil, "removed span is not resurrected by growing back")
		s, w = GetGrapheme(78, 3)
		check(s == " " && w == 1, "cell stays space after grow, got %q/%d", s, w)
		s, w = GetGrapheme(10, 5)
		check(s == gCJK && w == 2, "preserved span survives grow, got %q/%d", s, w)

		// --- Shrink cutting a width-1 head at the new right edge ---------
		check(SetGrapheme(79, 6, "Z", ColorWhite, ColorDefault) == nil, "narrow span at last column")
		back_buffer.resize(79, gtestH)
		graphemeHandleResize(79, gtestH)
		check(spanAtHead(79, 6) == nil, "edge narrow span removed on shrink")
		s, w = GetGrapheme(79, 6)
		check(s == "" && w == 0, "coordinate outside the narrowed buffer reports empty/0, got %q/%d", s, w)
		back_buffer.resize(gtestW, gtestH)
		graphemeHandleResize(gtestW, gtestH)
		check(spanAtHead(79, 6) == nil, "edge span not resurrected after grow")

		// --- Sync repaints the complete current spans ----------------------
		f, err := os.CreateTemp("", "grapheme-sync-*.out")
		check(err == nil, "create temp output file: %v", err)
		if err == nil {
			defer os.Remove(f.Name())
			defer f.Close()
			out = f
			outfd = f.Fd()

			check(SetGrapheme(5, 4, gEmoji, ColorWhite, ColorDefault) == nil, "span to repaint via Sync")
			// Prime the frame exactly like a prior Flush would, then drop the
			// buffered bytes: Sync must still force a full repaint.
			renderGraphemeFrame()
			outbuf.Reset()

			check(Sync() == nil, "Sync completes")
			data, readErr := os.ReadFile(f.Name())
			check(readErr == nil, "read Sync output: %v", readErr)
			payload := string(data)
			check(strings.Contains(payload, gEmoji), "Sync output contains the complete emoji bytes")
			check(strings.Contains(payload, "\x1b[2J"), "Sync clears the screen first")
			check(len(graphemeFront) > 0, "Sync leaves a populated front frame")
		}
	})
}
