package vt10x_test

import (
	"bufio"
	"bytes"
	"io"
	"strings"
	"testing"

	"github.com/hinshun/vt10x"
)

// sbctBoldBit is the internal attrBold flag (state.go declares the attribute
// bits with iota starting at attrReverse=1, so attrBold == 1<<2 == 4). The
// external test package cannot name the unexported constant, so the raw
// Glyph.Mode bit is asserted.
const sbctBoldBit int16 = 1 << 2

// sbctWrapBit is the internal attrWrap flag (the eighth bit, value 1<<6).
const sbctWrapBit int16 = 1 << 6

func sbctNew(t *testing.T, cols, rows, limit int, w io.Writer) (vt10x.Terminal, vt10x.ScrollbackView) {
	t.Helper()
	opts := []vt10x.TerminalOption{vt10x.WithSize(cols, rows)}
	if w != nil {
		opts = append(opts, vt10x.WithWriter(w))
	}
	if limit >= 0 {
		opts = append(opts, vt10x.WithScrollback(limit))
	}
	term := vt10x.New(opts...)
	sv, ok := term.(vt10x.ScrollbackView)
	if !ok {
		t.Fatalf("New with scrollback limit %d does not implement vt10x.ScrollbackView", limit)
	}
	return term, sv
}

func sbctWrite(t *testing.T, term vt10x.Terminal, s string) {
	t.Helper()
	if _, err := term.Write([]byte(s)); err != nil {
		t.Fatalf("Write %q failed: %v", s, err)
	}
}

// All view reads go through the documented Lock/Unlock convention; ScrollView
// self-locks and is therefore called outside the lock.
func sbctViewChar(t *testing.T, term vt10x.Terminal, sv vt10x.ScrollbackView, x, y int) rune {
	t.Helper()
	term.Lock()
	defer term.Unlock()
	return sv.ViewCell(x, y).Char
}

func sbctViewGlyph(t *testing.T, term vt10x.Terminal, sv vt10x.ScrollbackView, x, y int) vt10x.Glyph {
	t.Helper()
	term.Lock()
	defer term.Unlock()
	return sv.ViewCell(x, y)
}

func sbctLiveChar(t *testing.T, term vt10x.Terminal, x, y int) rune {
	t.Helper()
	term.Lock()
	defer term.Unlock()
	return term.Cell(x, y).Char
}

func sbctOffset(t *testing.T, term vt10x.Terminal, sv vt10x.ScrollbackView) int {
	t.Helper()
	term.Lock()
	defer term.Unlock()
	return sv.ViewOffset()
}

func sbctHistoryLen(t *testing.T, term vt10x.Terminal, sv vt10x.ScrollbackView) int {
	t.Helper()
	term.Lock()
	defer term.Unlock()
	return sv.HistoryLen()
}

func sbctViewCursor(t *testing.T, term vt10x.Terminal, sv vt10x.ScrollbackView) (vt10x.Cursor, bool) {
	t.Helper()
	term.Lock()
	defer term.Unlock()
	return sv.ViewCursor()
}

func sbctLiveCursor(t *testing.T, term vt10x.Terminal) vt10x.Cursor {
	t.Helper()
	term.Lock()
	defer term.Unlock()
	return term.Cursor()
}

func sbctViewCol0(t *testing.T, term vt10x.Terminal, sv vt10x.ScrollbackView, rows int) string {
	t.Helper()
	var b strings.Builder
	for y := 0; y < rows; y++ {
		b.WriteRune(sbctViewChar(t, term, sv, 0, y))
	}
	return b.String()
}

func sbctLiveCol0(t *testing.T, term vt10x.Terminal, rows int) string {
	t.Helper()
	var b strings.Builder
	for y := 0; y < rows; y++ {
		b.WriteRune(sbctLiveChar(t, term, 0, y))
	}
	return b.String()
}

func sbctViewRow(t *testing.T, term vt10x.Terminal, sv vt10x.ScrollbackView, cols, y int) string {
	t.Helper()
	term.Lock()
	defer term.Unlock()
	r := make([]rune, cols)
	for x := 0; x < cols; x++ {
		r[x] = sv.ViewCell(x, y).Char
	}
	return string(r)
}

// sbctAssertViewEqualsLive locks once and compares every review cell with the
// live Cell of the same coordinate (valid at offset 0 / alt screen).
func sbctAssertViewEqualsLive(t *testing.T, term vt10x.Terminal, sv vt10x.ScrollbackView, cols, rows int) {
	t.Helper()
	term.Lock()
	defer term.Unlock()
	for y := 0; y < rows; y++ {
		for x := 0; x < cols; x++ {
			want := term.Cell(x, y)
			got := sv.ViewCell(x, y)
			if got != want {
				t.Fatalf("ViewCell(%d,%d)=%+v != live Cell=%+v", x, y, got, want)
			}
		}
	}
}

// TestScrollbackContract exercises the scrollback contract described in the
// task: real New/Write/Parse/Resize input paths, lock-convention reads, the
// anchored review window, capacity eviction, capture-source discrimination
// (DL vs full-height SU, local regions), main/alt switching, column resize
// semantics, style/color preservation and writer query replies.
func TestScrollbackContract(t *testing.T) {
	t.Run("disabledByDefaultAndNonPositive", func(t *testing.T) {
		for _, limit := range []int{0, -1, -42} {
			term := vt10x.New(vt10x.WithSize(6, 3), vt10x.WithScrollback(limit))
			sv, ok := term.(vt10x.ScrollbackView)
			if !ok {
				t.Fatalf("limit %d: terminal does not implement ScrollbackView", limit)
			}
			sbctWrite(t, term, "A\r\nB\r\nC\r\nD")
			if n := sbctHistoryLen(t, term, sv); n != 0 {
				t.Fatalf("limit %d: HistoryLen=%d, want 0 (history disabled)", limit, n)
			}
			sv.ScrollView(100) // must clamp to a safe no-op
			if off := sbctOffset(t, term, sv); off != 0 {
				t.Fatalf("limit %d: ViewOffset=%d, want 0", limit, off)
			}
			if got := sbctViewCol0(t, term, sv, 3); got != "BCD" {
				t.Fatalf("limit %d: view col0=%q, want live BCD", limit, got)
			}
			sbctAssertViewEqualsLive(t, term, sv, 6, 3)
		}

		// The option is absent entirely for a plain New.
		term := vt10x.New(vt10x.WithSize(6, 3))
		sv, ok := term.(vt10x.ScrollbackView)
		if !ok {
			t.Fatal("plain New does not expose ScrollbackView")
		}
		sbctWrite(t, term, "A\r\nB\r\nC\r\nD")
		if n := sbctHistoryLen(t, term, sv); n != 0 {
			t.Fatalf("default HistoryLen=%d, want 0", n)
		}
	})

	t.Run("canonicalAnchorStaysPutWhileOutputArrives", func(t *testing.T) {
		// Fixed three-row screen with capacity two: the exact sequence from
		// the contract prose.
		term, sv := sbctNew(t, 12, 3, 2, nil)
		sbctWrite(t, term, "A\r\nB\r\nC\r\nD")

		if n := sbctHistoryLen(t, term, sv); n != 1 {
			t.Fatalf("HistoryLen=%d, want 1 (A)", n)
		}
		if got := sbctLiveCol0(t, term, 3); got != "BCD" {
			t.Fatalf("live col0=%q, want BCD", got)
		}

		// Scroll up one row: the window is A (history) + B,C (live).
		sv.ScrollView(1)
		if off := sbctOffset(t, term, sv); off != 1 {
			t.Fatalf("ViewOffset after ScrollView(1)=%d, want 1", off)
		}
		if got := sbctViewCol0(t, term, sv, 3); got != "ABC" {
			t.Fatalf("review col0=%q, want ABC", got)
		}

		// Browsing hides the review cursor; the live cursor is untouched and
		// still reports its real position (after D: x=1, y=2).
		cur, visible := sbctViewCursor(t, term, sv)
		if visible {
			t.Fatal("ViewCursor visible=true while offset>0, want false")
		}
		if live := sbctLiveCursor(t, term); cur != live {
			t.Fatalf("ViewCursor=%+v != live Cursor=%+v", cur, live)
		}
		if cur.X != 1 || cur.Y != 2 {
			t.Fatalf("live cursor=(%d,%d), want (1,2)", cur.X, cur.Y)
		}

		// More output while the same top row is anchored: the view must keep
		// showing A,B,C instead of drifting to B,C,D.
		sbctWrite(t, term, "\r\nE")
		if got := sbctViewCol0(t, term, sv, 3); got != "ABC" {
			t.Fatalf("after \\r\\nE review col0=%q, want ABC (anchored A must remain)", got)
		}
		// A is now two rows back from the live top C; the offset is derived
		// from the anchored line rather than frozen at the old scalar.
		if off := sbctOffset(t, term, sv); off != 2 {
			t.Fatalf("ViewOffset after new output=%d, want 2", off)
		}
		if got := sbctLiveCol0(t, term, 3); got != "CDE" {
			t.Fatalf("live col0=%q, want CDE", got)
		}

		// Scrolling toward newer output twice returns to offset 0 and the
		// view resumes following the live screen.
		sv.ScrollView(-1)
		if got := sbctViewCol0(t, term, sv, 3); got != "BCD" {
			t.Fatalf("one step newer review col0=%q, want BCD (anchor B)", got)
		}
		sv.ScrollView(-1)
		if off := sbctOffset(t, term, sv); off != 0 {
			t.Fatalf("ViewOffset=%d after scrolling back to live, want 0", off)
		}
		sbctAssertViewEqualsLive(t, term, sv, 12, 3)
		cur, visible = sbctViewCursor(t, term, sv)
		if !visible {
			t.Fatal("ViewCursor visible=false at offset 0, want CursorVisible")
		}
		if live := sbctLiveCursor(t, term); cur != live || !term.CursorVisible() {
			t.Fatalf("offset-0 ViewCursor=%+v visible=%v; live=%+v CursorVisible=%v",
				cur, visible, live, term.CursorVisible())
		}

		// Once back at offset 0, new output is followed immediately.
		sbctWrite(t, term, "\r\nF")
		if got := sbctViewCol0(t, term, sv, 3); got != "DEF" {
			t.Fatalf("after return-to-live + \\r\\nF view col0=%q, want DEF", got)
		}
		if got := sbctLiveCol0(t, term, 3); got != "DEF" {
			t.Fatalf("live col0=%q, want DEF", got)
		}
	})

	t.Run("viewCursorVisibilityFollowsCursorMode", func(t *testing.T) {
		term, sv := sbctNew(t, 8, 3, 4, nil)
		sbctWrite(t, term, "\x1b[?25l") // DECTCEM off -> ModeHide
		if term.CursorVisible() {
			t.Fatal("setup: CursorVisible=true after CSI ? 25 l")
		}
		cur, visible := sbctViewCursor(t, term, sv)
		if visible {
			t.Fatal("offset 0 with hidden cursor: ViewCursor flag=true, want false")
		}
		if live := sbctLiveCursor(t, term); cur != live {
			t.Fatalf("ViewCursor=%+v != live Cursor=%+v", cur, live)
		}

		sbctWrite(t, term, "A\r\nB\r\nC\r\nD")
		if _, visible := sbctViewCursor(t, term, sv); visible {
			t.Fatal("offset 0 with ModeHide: ViewCursor flag=true, want false")
		}
		sv.ScrollView(1)
		if _, visible := sbctViewCursor(t, term, sv); visible {
			t.Fatal("reviewing: ViewCursor flag=true, want false regardless of mode")
		}
		sv.ScrollView(-1)
		sbctWrite(t, term, "\x1b[?25h") // DECTCEM on
		if !term.CursorVisible() {
			t.Fatal("setup: CursorVisible=false after CSI ? 25 h")
		}
		if _, visible := sbctViewCursor(t, term, sv); !visible {
			t.Fatal("offset 0 with visible cursor: ViewCursor flag=false, want true")
		}
	})

	t.Run("capacityEvictionAndAnchorRehome", func(t *testing.T) {
		// Six lines through a three-row screen with capacity two leaves the
		// newest two physical rows (C,D) in history.
		term, sv := sbctNew(t, 8, 3, 2, nil)
		sbctWrite(t, term, "A\r\nB\r\nC\r\nD\r\nE\r\nF\r\n")
		if n := sbctHistoryLen(t, term, sv); n != 2 {
			t.Fatalf("HistoryLen=%d, want 2", n)
		}

		sv.ScrollView(2) // clamp to the oldest retained line
		if off := sbctOffset(t, term, sv); off != 2 {
			t.Fatalf("ViewOffset=%d, want 2", off)
		}
		if got := sbctViewCol0(t, term, sv, 3); got != "CDE" {
			t.Fatalf("oldest window col0=%q, want CDE (C,D history + E live)", got)
		}

		sv.ScrollView(-1)
		if got := sbctViewCol0(t, term, sv, 3); got != "DEF" {
			t.Fatalf("one newer col0=%q, want DEF", got)
		}
		sv.ScrollView(-1)
		if got := sbctViewCol0(t, term, sv, 3); got != "EF " {
			t.Fatalf("live window col0=%q, want %q", got, "EF ")
		}

		// Out-of-range scrolling is clamped on both ends.
		sv.ScrollView(10)
		if off := sbctOffset(t, term, sv); off != 2 {
			t.Fatalf("over-scroll older offset=%d, want 2", off)
		}
		if got := sbctViewCol0(t, term, sv, 3); got != "CDE" {
			t.Fatalf("clamped oldest col0=%q, want CDE", got)
		}
		sv.ScrollView(-10)
		if off := sbctOffset(t, term, sv); off != 0 {
			t.Fatalf("over-scroll newer offset=%d, want 0", off)
		}

		// While anchored on A, force A out of the capacity-two ring: the
		// window must continue from the oldest still-available line B and
		// never point at reused live storage.
		term2, sv2 := sbctNew(t, 8, 3, 2, nil)
		sbctWrite(t, term2, "A\r\nB\r\nC\r\nD")
		sv2.ScrollView(1)
		if got := sbctViewCol0(t, term2, sv2, 3); got != "ABC" {
			t.Fatalf("initial review col0=%q, want ABC", got)
		}
		sbctWrite(t, term2, "\r\nE\r\nF") // captures B then C; A is evicted
		if n := sbctHistoryLen(t, term2, sv2); n != 2 {
			t.Fatalf("HistoryLen after eviction=%d, want 2", n)
		}
		if got := sbctViewCol0(t, term2, sv2, 3); got != "BCD" {
			t.Fatalf("post-eviction review col0=%q, want BCD (oldest retained B)", got)
		}
		if off := sbctOffset(t, term2, sv2); off != 2 {
			t.Fatalf("post-eviction offset=%d, want 2 (clamped to oldest)", off)
		}
		sv2.ScrollView(-1)
		if got := sbctViewCol0(t, term2, sv2, 3); got != "CDE" {
			t.Fatalf("after rehome, one newer col0=%q, want CDE", got)
		}
		sv2.ScrollView(-1)
		if got := sbctViewCol0(t, term2, sv2, 3); got != "DEF" {
			t.Fatalf("return live col0=%q, want DEF", got)
		}
	})

	t.Run("DLAtFirstRowDoesNotCaptureFullSUDoes", func(t *testing.T) {
		// DL with the cursor on the first row runs the same move code as
		// SU but is a line deletion: it must never add history.
		dl, svDL := sbctNew(t, 8, 3, 2, nil)
		sbctWrite(t, dl, "A\r\nB\r\nC")
		if n := sbctHistoryLen(t, dl, svDL); n != 0 {
			t.Fatalf("setup HistoryLen=%d, want 0", n)
		}
		sbctWrite(t, dl, "\x1b[1;1H") // CUP to row 1, col 1 (first row)
		sbctWrite(t, dl, "\x1b[M")    // DL 1
		if n := sbctHistoryLen(t, dl, svDL); n != 0 {
			t.Fatalf("DL at first row recorded %d history lines, want 0", n)
		}
		if got := sbctLiveCol0(t, dl, 3); got != "BC " {
			t.Fatalf("post-DL live col0=%q, want %q", got, "BC ")
		}
		if off := sbctOffset(t, dl, svDL); off != 0 {
			t.Fatalf("post-DL offset=%d, want 0", off)
		}
		sbctAssertViewEqualsLive(t, dl, svDL, 8, 3)

		// Full-height SU with the same starting screen and cursor position
		// records the leaving top row A.
		su, svSU := sbctNew(t, 8, 3, 2, nil)
		sbctWrite(t, su, "A\r\nB\r\nC")
		sbctWrite(t, su, "\x1b[1;1H")
		sbctWrite(t, su, "\x1b[S") // SU 1
		if n := sbctHistoryLen(t, su, svSU); n != 1 {
			t.Fatalf("full SU HistoryLen=%d, want 1", n)
		}
		if got := sbctLiveCol0(t, su, 3); got != "BC " {
			t.Fatalf("post-SU live col0=%q, want %q", got, "BC ")
		}
		svSU.ScrollView(1)
		if got := sbctViewCol0(t, su, svSU, 3); got != "ABC" {
			t.Fatalf("post-SU review col0=%q, want ABC", got)
		}

		// SU with n=2 records both rows that leave.
		su2, sv2 := sbctNew(t, 8, 3, 2, nil)
		sbctWrite(t, su2, "A\r\nB\r\nC")
		sbctWrite(t, su2, "\x1b[1;1H")
		sbctWrite(t, su2, "\x1b[2S")
		if n := sbctHistoryLen(t, su2, sv2); n != 2 {
			t.Fatalf("SU 2 HistoryLen=%d, want 2", n)
		}
		sv2.ScrollView(2)
		if got := sbctViewCol0(t, su2, sv2, 3); got != "ABC" {
			t.Fatalf("SU 2 review col0=%q, want ABC", got)
		}
	})

	t.Run("captureSourcesAndLocalScrollRegion", func(t *testing.T) {
		// IND (ESC D) at the bottom margin.
		ind, svIND := sbctNew(t, 8, 3, 8, nil)
		sbctWrite(t, ind, "A\r\nB\r\nC")
		sbctWrite(t, ind, "\x1bD")
		if n := sbctHistoryLen(t, ind, svIND); n != 1 {
			t.Fatalf("IND HistoryLen=%d, want 1", n)
		}
		svIND.ScrollView(1)
		if got := sbctViewCol0(t, ind, svIND, 3); got != "ABC" {
			t.Fatalf("IND review col0=%q, want ABC", got)
		}

		// NEL (ESC E) at the bottom margin.
		nel, svNEL := sbctNew(t, 8, 3, 8, nil)
		sbctWrite(t, nel, "A\r\nB\r\nC")
		sbctWrite(t, nel, "\x1bE")
		if n := sbctHistoryLen(t, nel, svNEL); n != 1 {
			t.Fatalf("NEL HistoryLen=%d, want 1", n)
		}
		svNEL.ScrollView(1)
		if got := sbctViewCol0(t, nel, svNEL, 3); got != "ABC" {
			t.Fatalf("NEL review col0=%q, want ABC", got)
		}

		// Automatic wrap at the bottom row with four columns: the first
		// four-char row leaves through a full-height scroll and is kept at
		// its original width (no reflow).
		aw, svAW := sbctNew(t, 4, 3, 8, nil)
		sbctWrite(t, aw, "ABCD"+"EFGH"+"IJKL"+"M")
		if n := sbctHistoryLen(t, aw, svAW); n != 1 {
			t.Fatalf("auto-wrap HistoryLen=%d, want 1", n)
		}
		svAW.ScrollView(1)
		if got := sbctViewRow(t, aw, svAW, 4, 0); got != "ABCD" {
			t.Fatalf("auto-wrap history row=%q, want ABCD", got)
		}
		if got := sbctViewRow(t, aw, svAW, 4, 1); got != "EFGH" {
			t.Fatalf("auto-wrap view row1=%q, want EFGH", got)
		}
		if got := sbctViewRow(t, aw, svAW, 4, 2); got != "IJKL" {
			t.Fatalf("auto-wrap view row2=%q, want IJKL", got)
		}
		if g := sbctViewGlyph(t, aw, svAW, 3, 0); g.Mode&sbctWrapBit == 0 {
			t.Fatalf("wrapped history cell D Mode=%d, want attrWrap bit %d", g.Mode, sbctWrapBit)
		}

		// A DECSTBM local region (rows 2..4 of 5): bottom newline, local SU
		// and local DL must all stay out of main history.
		reg, svReg := sbctNew(t, 8, 5, 8, nil)
		sbctWrite(t, reg, "\x1b[2;4r") // top=1, bottom=3
		sbctWrite(t, reg, "\x1b[4;1H") // cursor to region bottom (y=3)
		sbctWrite(t, reg, "X\r\n")     // bottom newline inside region
		if n := sbctHistoryLen(t, reg, svReg); n != 0 {
			t.Fatalf("local newline recorded %d lines, want 0", n)
		}
		sbctWrite(t, reg, "\x1b[S") // local SU
		if n := sbctHistoryLen(t, reg, svReg); n != 0 {
			t.Fatalf("local SU recorded %d lines, want 0", n)
		}
		sbctWrite(t, reg, "\x1b[2;1H\x1b[M") // DL at region top
		if n := sbctHistoryLen(t, reg, svReg); n != 0 {
			t.Fatalf("local DL recorded %d lines, want 0", n)
		}

		// Reset to the full region and write a marker on the top row; the
		// next full-height scroll must capture it again.
		sbctWrite(t, reg, "\x1b[r\x1b[1;1HTOP")
		sbctWrite(t, reg, "\x1b[5;1H")
		sbctWrite(t, reg, "Z\r\n")
		if n := sbctHistoryLen(t, reg, svReg); n != 1 {
			t.Fatalf("full scroll after region reset HistoryLen=%d, want 1", n)
		}
		svReg.ScrollView(1)
		if got := sbctViewRow(t, reg, svReg, 8, 0); !strings.HasPrefix(got, "TOP") {
			t.Fatalf("post-reset history row=%q, want prefix TOP", got)
		}
	})

	t.Run("ED3JAndED2J", func(t *testing.T) {
		// Main CSI 3 J: clear history and return to live, but keep the
		// live picture (B,C,D).
		m, sv := sbctNew(t, 8, 3, 4, nil)
		sbctWrite(t, m, "A\r\nB\r\nC\r\nD")
		sbctWrite(t, m, "\x1b[3J")
		if n := sbctHistoryLen(t, m, sv); n != 0 {
			t.Fatalf("CSI 3 J HistoryLen=%d, want 0", n)
		}
		if off := sbctOffset(t, m, sv); off != 0 {
			t.Fatalf("CSI 3 J offset=%d, want 0", off)
		}
		if got := sbctLiveCol0(t, m, 3); got != "BCD" {
			t.Fatalf("CSI 3 J live col0=%q, want BCD (live screen preserved)", got)
		}

		// CSI 3 J while reviewing jumps back to the live screen.
		m2, sv2 := sbctNew(t, 8, 3, 4, nil)
		sbctWrite(t, m2, "A\r\nB\r\nC\r\nD")
		sv2.ScrollView(1)
		if got := sbctViewCol0(t, m2, sv2, 3); got != "ABC" {
			t.Fatalf("pre-3J review=%q, want ABC", got)
		}
		sbctWrite(t, m2, "\x1b[3J")
		if off := sbctOffset(t, m2, sv2); off != 0 {
			t.Fatalf("review + CSI 3 J offset=%d, want 0", off)
		}
		if got := sbctViewCol0(t, m2, sv2, 3); got != "BCD" {
			t.Fatalf("review + CSI 3 J view=%q, want live BCD", got)
		}

		// CSI 2 J keeps its original clear-screen behavior and must not
		// touch history.
		m3, sv3 := sbctNew(t, 8, 3, 4, nil)
		sbctWrite(t, m3, "A\r\nB\r\nC\r\nD")
		sbctWrite(t, m3, "\x1b[2J")
		if n := sbctHistoryLen(t, m3, sv3); n != 1 {
			t.Fatalf("CSI 2 J HistoryLen=%d, want 1 (history untouched)", n)
		}
		for y := 0; y < 3; y++ {
			if c := sbctLiveChar(t, m3, 0, y); c != ' ' {
				t.Fatalf("CSI 2 J live Cell(0,%d)=%q, want space", y, c)
			}
		}
		sv3.ScrollView(1)
		if got := sbctViewCol0(t, m3, sv3, 3); got != "A  " {
			t.Fatalf("CSI 2 J review col0=%q, want %q (A retained over cleared live)", got, "A  ")
		}
	})

	t.Run("alternateScreenPreservesMainPosition", func(t *testing.T) {
		term, sv := sbctNew(t, 8, 3, 4, nil)
		sbctWrite(t, term, "A\r\nB\r\nC\r\nD") // main history [A], live BCD
		sv.ScrollView(1)                       // main review shows ABC

		// Enter the alternate screen (1049).
		sbctWrite(t, term, "\x1b[?1049h")

		if off := sbctOffset(t, term, sv); off != 0 {
			t.Fatalf("alt screen ViewOffset=%d, want 0", off)
		}
		sv.ScrollView(9) // must be a no-op that preserves the main anchor
		if off := sbctOffset(t, term, sv); off != 0 {
			t.Fatalf("alt screen after ScrollView offset=%d, want 0", off)
		}
		// The view now renders the (initially blank) alternate screen.
		if c := sbctViewChar(t, term, sv, 0, 0); c != ' ' {
			t.Fatalf("alt ViewCell(0,0)=%q, want blank", c)
		}
		cur, visible := sbctViewCursor(t, term, sv)
		if !visible || cur != sbctLiveCursor(t, term) || !term.CursorVisible() {
			t.Fatalf("alt ViewCursor=%+v visible=%v; live=%+v CursorVisible=%v",
				cur, visible, sbctLiveCursor(t, term), term.CursorVisible())
		}

		// Alternate output scrolls inside the alt screen but never feeds
		// main history; alt CSI 3 J must not clear main history either.
		sbctWrite(t, term, "X\r\nY\r\nZ\r\nW\x1b[3J")
		if n := sbctHistoryLen(t, term, sv); n != 1 {
			t.Fatalf("alt activity HistoryLen=%d, want 1 (main A)", n)
		}
		// Active live screen is now the alt screen: Y,Z,W.
		if got := sbctLiveCol0(t, term, 3); got != "YZW" {
			t.Fatalf("alt live col0=%q, want YZW", got)
		}
		if got := sbctViewCol0(t, term, sv, 3); got != "YZW" {
			t.Fatalf("alt view col0=%q, want YZW", got)
		}

		// Leave the alternate screen: the main review position is restored
		// because the anchored A line is still retained.
		sbctWrite(t, term, "\x1b[?1049l")
		if off := sbctOffset(t, term, sv); off != 1 {
			t.Fatalf("back on main ViewOffset=%d, want 1 (position restored)", off)
		}
		if got := sbctViewCol0(t, term, sv, 3); got != "ABC" {
			t.Fatalf("restored main review col0=%q, want ABC", got)
		}
		if got := sbctLiveCol0(t, term, 3); got != "BCD" {
			t.Fatalf("main live col0=%q, want BCD (untouched while away)", got)
		}
		if _, visible := sbctViewCursor(t, term, sv); visible {
			t.Fatal("main review cursor should be hidden again at offset>0")
		}

		// Scrolling back to live and producing output resumes following.
		sv.ScrollView(-1)
		sbctAssertViewEqualsLive(t, term, sv, 8, 3)
		sbctWrite(t, term, "\r\nE")
		if got := sbctViewCol0(t, term, sv, 3); got != "CDE" {
			t.Fatalf("post-alt resume view col0=%q, want CDE", got)
		}
	})

	t.Run("columnResizeClipsAndPadsWithoutReflow", func(t *testing.T) {
		// Wide history row with a recognizable suffix: narrow clips it,
		// widening restores the original suffix.
		wide, svWide := sbctNew(t, 20, 3, 4, nil)
		sbctWrite(t, wide, "0123456789ABCDEFGHIJ\r\nB\r\nC\r\nD")
		svWide.ScrollView(1)
		if g := sbctViewGlyph(t, wide, svWide, 0, 0); g.Char != '0' {
			t.Fatalf("wide history prefix=%q, want 0", g.Char)
		}
		if g := sbctViewGlyph(t, wide, svWide, 19, 0); g.Char != 'J' {
			t.Fatalf("wide history suffix x19=%q, want J", g.Char)
		}

		wide.Resize(10, 3) // real Resize input path; keeps the anchor row
		if off := sbctOffset(t, wide, svWide); off != 1 {
			t.Fatalf("after narrow ViewOffset=%d, want 1 (top row kept)", off)
		}
		if got := sbctViewRow(t, wide, svWide, 10, 0); got != "0123456789" {
			t.Fatalf("narrowed history row=%q, want clipped 0123456789", got)
		}

		wide.Resize(20, 3) // widen again
		if got := sbctViewGlyph(t, wide, svWide, 15, 0).Char; got != 'F' {
			t.Fatalf("re-widened history x15=%q, want F (original suffix restored)", got)
		}
		if got := sbctViewGlyph(t, wide, svWide, 19, 0).Char; got != 'J' {
			t.Fatalf("re-widened history x19=%q, want J", got)
		}
		if got := sbctViewRow(t, wide, svWide, 20, 0); got != "0123456789ABCDEFGHIJ" {
			t.Fatalf("re-widened history row=%q, want full original", got)
		}

		// A history row captured at the narrow width is padded with default
		// spaces when the terminal is widened beyond its stored width.
		narrow, svNarrow := sbctNew(t, 10, 3, 4, nil)
		sbctWrite(t, narrow, "SHORT\r\nB\r\nC\r\nD")
		svNarrow.ScrollView(1)
		narrow.Resize(20, 3)
		if g := sbctViewGlyph(t, narrow, svNarrow, 0, 0); g.Char != 'S' {
			t.Fatalf("narrow history prefix=%q, want S", g.Char)
		}
		pad := sbctViewGlyph(t, narrow, svNarrow, 15, 0)
		if pad.Char != ' ' || pad.FG != vt10x.DefaultFG || pad.BG != vt10x.DefaultBG {
			t.Fatalf("wide padding cell=%+v, want default blank", pad)
		}

		// Row-count change also keeps the anchored top row first; the taller
		// window simply reveals the additional live (default blank) row.
		rows, svRows := sbctNew(t, 10, 3, 4, nil)
		sbctWrite(t, rows, "A\r\nB\r\nC\r\nD")
		svRows.ScrollView(1)
		rows.Resize(10, 5)
		if off := sbctOffset(t, rows, svRows); off != 1 {
			t.Fatalf("after grow rows ViewOffset=%d, want 1 (anchor kept)", off)
		}
		if c := sbctViewChar(t, rows, svRows, 0, 0); c != 'A' {
			t.Fatalf("after grow top=%q, want A", c)
		}
		if c := sbctViewChar(t, rows, svRows, 0, 3); c != 'D' {
			t.Fatalf("after grow view y3=%q, want D (live bottom)", c)
		}
		if c := sbctViewChar(t, rows, svRows, 0, 4); c != ' ' {
			t.Fatalf("after grow new row y4=%q, want blank", c)
		}
	})

	t.Run("stylesColorsAndIndependentCopies", func(t *testing.T) {
		// Bold red text leaves with its style baked in; the live storage is
		// reused and overwritten but the history copy is unaffected.
		term, sv := sbctNew(t, 10, 3, 4, nil)
		sbctWrite(t, term, "\x1b[1;31mRED\x1b[m\r\nB\r\nC\r\nD")
		sv.ScrollView(1)

		for x, want := range map[int]rune{0: 'R', 1: 'E', 2: 'D'} {
			g := sbctViewGlyph(t, term, sv, x, 0)
			if g.Char != want {
				t.Fatalf("history[%d]=%q, want %q", x, g.Char, want)
			}
			if g.Mode&sbctBoldBit == 0 {
				t.Fatalf("history %q Mode=%d lost bold bit", want, g.Mode)
			}
			// setChar brightens bold ANSI red (FG=1) to LightRed (9).
			if g.FG != vt10x.LightRed {
				t.Fatalf("history %q FG=%d, want LightRed=%d", want, g.FG, vt10x.LightRed)
			}
		}

		// Overwrite the reused live row storage heavily and trigger another
		// scroll; the captured RED line must stay intact.
		sbctWrite(t, term, "OVERWRITE")
		sbctWrite(t, term, "\r\n")
		for x, want := range map[int]rune{0: 'R', 1: 'E', 2: 'D'} {
			g := sbctViewGlyph(t, term, sv, x, 0)
			if g.Char != want || g.Mode&sbctBoldBit == 0 || g.FG != vt10x.LightRed {
				t.Fatalf("history mutated after live reuse: cell %d = %+v", x, g)
			}
		}

		// Palette overrides (OSC 4) apply to history reads through the same
		// colorOverride rule as Cell.
		pal, svPal := sbctNew(t, 10, 3, 4, nil)
		sbctWrite(t, pal, "\x1b]4;1;rgb:ff/00/00\x07") // map palette color 1 (Red)
		sbctWrite(t, pal, "\x1b[31mX\x1b[m\r\nB\r\nC\r\nD")
		svPal.ScrollView(1)
		g := sbctViewGlyph(t, pal, svPal, 0, 0)
		if g.Char != 'X' {
			t.Fatalf("palette history char=%q, want X", g.Char)
		}
		if g.FG != vt10x.Color(0xff0000) {
			t.Fatalf("palette history FG=%d, want overridden 0xff0000", g.FG)
		}

		// The same override rule is observable on a real non-scrollback
		// terminal's Cell for a raw palette color.
		plainPal := vt10x.New(vt10x.WithSize(10, 3))
		sbctWrite(t, plainPal, "\x1b]4;1;rgb:ff/00/00\x07\x1b[31mX")
		if cg := plainPal.Cell(0, 0); cg.FG != vt10x.Color(0xff0000) {
			t.Fatalf("plain Cell override FG=%d, want 0xff0000", cg.FG)
		}
	})

	t.Run("writerRepliesMatchNonScrollbackTerminal", func(t *testing.T) {
		var bufSB, bufPlain bytes.Buffer
		sbTerm := vt10x.New(vt10x.WithWriter(&bufSB), vt10x.WithSize(20, 5), vt10x.WithScrollback(8))
		plainTerm := vt10x.New(vt10x.WithWriter(&bufPlain), vt10x.WithSize(20, 5))
		sbSV, ok := sbTerm.(vt10x.ScrollbackView)
		if !ok {
			t.Fatal("scrollback terminal missing ScrollbackView")
		}

		chunks := []string{
			"A\r\nB\r\nC\r\nD\r\nE\r\n",
			"\x1b[6n", // CPR cursor position report
			"\x1b[5n", // DSR device status report
			"F\r\nG\r\n",
			"\x1b[6n",
		}
		for i, chunk := range chunks {
			if _, err := sbTerm.Write([]byte(chunk)); err != nil {
				t.Fatalf("sb Write chunk %d: %v", i, err)
			}
			if _, err := plainTerm.Write([]byte(chunk)); err != nil {
				t.Fatalf("plain Write chunk %d: %v", i, err)
			}
			if i == 0 {
				// Browse on the scrollback terminal only; replies must be
				// driven by the live cursor and stay identical.
				sbSV.ScrollView(1)
			}
			if i == 2 {
				sbSV.ScrollView(0) // no-op relative move while reviewing
			}
		}
		sbSV.ScrollView(-1) // back to live before the final query? chunks already sent

		if !bytes.Equal(bufSB.Bytes(), bufPlain.Bytes()) {
			t.Fatalf("WithWriter replies differ:\nscrollback: %q\nplain:      %q",
				bufSB.Bytes(), bufPlain.Bytes())
		}
		if !bytes.Contains(bufSB.Bytes(), []byte("\x1b[")) {
			t.Fatalf("expected cursor query replies in writer output, got %q", bufSB.Bytes())
		}

		// Live state (Cell/Cursor/String) is identical between the two real
		// terminals even though one has history and was browsed.
		if sbTerm.Cursor() != plainTerm.Cursor() {
			t.Fatalf("Cursor mismatch: sb=%+v plain=%+v", sbTerm.Cursor(), plainTerm.Cursor())
		}
		if sbTerm.String() != plainTerm.String() {
			t.Fatalf("String mismatch:\nsb:\n%s\nplain:\n%s", sbTerm.String(), plainTerm.String())
		}
		for y := 0; y < 5; y++ {
			for x := 0; x < 20; x++ {
				if sbTerm.Cell(x, y) != plainTerm.Cell(x, y) {
					t.Fatalf("Cell(%d,%d) mismatch: sb=%+v plain=%+v", x, y, sbTerm.Cell(x, y), plainTerm.Cell(x, y))
				}
			}
		}
	})

	t.Run("parseInputPath", func(t *testing.T) {
		// Drive the real Parse entry point with a buffered reader.
		term, sv := sbctNew(t, 6, 3, 2, nil)
		br := bufio.NewReader(strings.NewReader("P\r\nQ\r\nR\r\nS"))
		if err := term.Parse(br); err != nil && err != io.EOF {
			t.Fatalf("Parse returned unexpected error: %v", err)
		}
		if n := sbctHistoryLen(t, term, sv); n != 1 {
			t.Fatalf("Parse path HistoryLen=%d, want 1 (P)", n)
		}
		if got := sbctLiveCol0(t, term, 3); got != "QRS" {
			t.Fatalf("Parse live col0=%q, want QRS", got)
		}
		sv.ScrollView(1)
		if got := sbctViewCol0(t, term, sv, 3); got != "PQR" {
			t.Fatalf("Parse review col0=%q, want PQR", got)
		}
	})
}
