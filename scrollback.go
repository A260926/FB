package vt10x

// WithScrollback enables retention of the physical lines that leave the main
// screen through a full-height upward scroll (bottom line feed, automatic
// wrap, IND, NEL and full-height SU). limit is the maximum number of retained
// physical lines: once the limit is reached the oldest line is discarded.
//
// The option is off by default and any non-positive limit disables history,
// matching a terminal without scrollback. The retained lines are independent
// copies of the glyphs, colors and styles as they left the screen; the live
// screen may reuse the same line storage afterwards without mutating history.
func WithScrollback(limit int) TerminalOption {
	return func(info *TerminalInfo) {
		info.scrollback = limit
	}
}

// Compile-time guarantees that the state (and thus the built-in *terminal,
// which embeds *State) exposes the optional view.
var _ ScrollbackView = (*State)(nil)

// ScrollbackView is the optional read side of the main screen scrollback.
// The Terminal returned by New always implements it; assert the capability
// where a host wants scrollback rendering:
//
//	sv, ok := term.(vt10x.ScrollbackView)
//
// The review window is Size().Rows() physical rows over the immutable history
// (oldest first) followed by the current live screen. ViewOffset == 0 is the
// live screen; a positive offset scrolls toward older output.
//
// The read methods (HistoryLen, ViewOffset, ViewCell, ViewCursor) follow the
// same locking convention as View.Cell and View.Cursor: the caller holds
// Terminal.Lock/Unlock around the reads. ScrollView takes the state lock
// itself, exactly like Terminal.Resize, and must not be called while the
// caller already holds the lock.
//
// While reviewing, the top row stays anchored to the same retained history
// line even when new output arrives. If that anchored line is evicted by the
// capacity, the window continues from the oldest retained line and the offset
// is clamped into range. Returning to offset 0 (scrolling toward newer
// output until clamped) resumes following new output.
//
// The alternate screen never contributes to history: while it is active the
// view shows the alternate screen, ViewOffset reports 0 and ScrollView is a
// no-op; the main screen's review position is preserved and restored when the
// alternate screen is left (provided the anchored line is still retained).
type ScrollbackView interface {
	// HistoryLen returns the number of retained main-screen physical lines.
	HistoryLen() int

	// ScrollView moves the review window by lines rows. A positive value
	// scrolls toward older output, a negative value toward newer output.
	// The resulting offset is clamped to [0, HistoryLen()]. It locks the
	// state internally.
	ScrollView(lines int)

	// ViewOffset returns the current review offset in rows: 0 means the
	// live screen, positive values count how far the window top is above
	// the live top. It always reports 0 while the alternate screen is active.
	// The caller must hold the state lock.
	ViewOffset() int

	// ViewCell returns the glyph at (x, y) in the current review window.
	// History rows keep the width they had when captured: a narrower current
	// width clips the display and a wider one is padded with default spaces,
	// so widening again reveals the original suffix. Color palette overrides
	// are applied with the same rules as Cell. The caller must hold the state
	// lock.
	ViewCell(x, y int) Glyph

	// ViewCursor returns the live cursor and whether a host should draw a
	// cursor in the review window. The flag is false while the offset is
	// positive (reviewing); at offset 0 it equals CursorVisible. The caller
	// must hold the state lock.
	ViewCursor() (Cursor, bool)
}

// HistoryLen returns the number of retained main-screen physical lines.
// The caller should hold the state lock when accessing terminal state.
func (t *State) HistoryLen() int {
	return len(t.sbHistory)
}

// ViewOffset returns the review offset described by ScrollbackView. It is
// derived from the stable anchor so that background output never silently
// shifts the top row the user is looking at.
func (t *State) ViewOffset() int {
	if t.mode&ModeAltScreen != 0 || t.sbAnchor == 0 {
		return 0
	}
	if ai, ok := t.sbAnchorIndexLocked(); ok {
		return len(t.sbHistory) - ai
	}
	return 0
}

// ScrollView moves the anchored review window by lines and clamps the result
// to the available history. It is safe to call without an external lock and
// takes the state mutex itself, mirroring Terminal.Resize.
func (t *State) ScrollView(lines int) {
	t.lock()
	defer t.unlock()

	if t.sbLimit <= 0 || t.mode&ModeAltScreen != 0 {
		return
	}

	h := len(t.sbHistory)
	o := t.viewOffsetLocked()
	o = clamp(o+lines, 0, h)
	if o == 0 {
		t.sbAnchor = 0
		return
	}
	// offset h-ai identifies the anchored history index; o in [1, h] maps to
	// ai in [0, h-1], which always exists.
	t.sbAnchor = t.sbHistory[h-o].id
}

// ViewCell returns the glyph at (x, y) of the review window and applies the
// palette override exactly like State.Cell. The caller must hold the lock.
func (t *State) ViewCell(x, y int) Glyph {
	g := t.viewGlyphLocked(x, y)
	if fg, ok := t.colorOverride[g.FG]; ok {
		g.FG = fg
	}
	if bg, ok := t.colorOverride[g.BG]; ok {
		g.BG = bg
	}
	return g
}

// ViewCursor reports the live cursor together with its review visibility.
// While a history position is shown the host must hide its cursor; on the
// live screen (including the alternate screen, which reports offset 0) the
// result matches Cursor and CursorVisible.
func (t *State) ViewCursor() (Cursor, bool) {
	if t.mode&ModeAltScreen != 0 || t.sbAnchor == 0 {
		return t.cur, t.CursorVisible()
	}
	return t.cur, false
}

// viewOffsetLocked is the lock-held counterpart of ViewOffset.
func (t *State) viewOffsetLocked() int {
	if t.sbAnchor == 0 {
		return 0
	}
	if ai, ok := t.sbAnchorIndexLocked(); ok {
		return len(t.sbHistory) - ai
	}
	t.normalizeViewAnchorLocked()
	if t.sbAnchor == 0 {
		return 0
	}
	if ai, ok := t.sbAnchorIndexLocked(); ok {
		return len(t.sbHistory) - ai
	}
	return 0
}

// sbAnchorIndexLocked resolves the stable anchor id to its current index in
// the oldest-first history slice.
func (t *State) sbAnchorIndexLocked() (int, bool) {
	if t.sbAnchor == 0 {
		return 0, false
	}
	for i := range t.sbHistory {
		if t.sbHistory[i].id == t.sbAnchor {
			return i, true
		}
	}
	return 0, false
}

// viewGlyphLocked maps a review-window coordinate to the backing history row
// or the current live row. The window starts at the anchored history line and
// continues through newer history and then the live screen, so a window of
// rows rows always covers the requested y.
func (t *State) viewGlyphLocked(x, y int) Glyph {
	if t.mode&ModeAltScreen != 0 || t.sbAnchor == 0 {
		return t.lines[y][x]
	}

	ai, ok := t.sbAnchorIndexLocked()
	if !ok {
		return t.lines[y][x]
	}

	h := len(t.sbHistory)
	stream := ai + y
	if stream < h {
		row := t.sbHistory[stream].cells
		if x < len(row) {
			return row[x]
		}
		// History was captured at another column count: pad with the
		// default blank glyph, exactly as a freshly allocated cell.
		return Glyph{Char: ' ', FG: DefaultFG, BG: DefaultBG}
	}
	return t.lines[stream-h][x]
}

// fullMainScroll reports whether an upward scroll moves the entire main
// screen height. Only those scrolls leave physical rows that belong in the
// scrollback: a DECSTBM sub-region scroll, DL deletion (which reuses
// scrollUp), downward scroll, resize trimming and alternate-screen output
// must never feed history.
func (t *State) fullMainScroll() bool {
	return t.sbLimit > 0 &&
		t.mode&ModeAltScreen == 0 &&
		t.top == 0 &&
		t.bottom == t.rows-1
}

// appendScrollback deep-copies the n top rows currently leaving the main
// screen and appends them to the capped history ring. It must be called
// before the corresponding scrollUp mutates and rotates t.lines.
func (t *State) appendScrollback(n int) {
	if !t.fullMainScroll() || n <= 0 {
		return
	}
	if n > t.rows {
		n = t.rows
	}
	for i := 0; i < n; i++ {
		row := t.lines[i]
		if len(row) == 0 {
			continue
		}
		cells := make(line, len(row))
		copy(cells, row)

		t.sbNextID++
		rec := scrollRow{id: t.sbNextID, cells: cells}
		if len(t.sbHistory) >= t.sbLimit {
			// Release the evicted record's slice before reslicing so the
			// retired backing array is not retained by the ring.
			t.sbHistory[0] = scrollRow{}
			t.sbHistory = t.sbHistory[1:]
		}
		t.sbHistory = append(t.sbHistory, rec)
	}
	t.normalizeViewAnchorLocked()
}

// clearScrollback drops all retained main-screen history and returns the
// review window to the live screen without touching the live grid. On the
// alternate screen CSI 3 J must not affect the main screen's history.
func (t *State) clearScrollback() {
	if t.mode&ModeAltScreen != 0 {
		return
	}
	t.sbHistory = nil
	t.sbAnchor = 0
}

// normalizeViewAnchorLocked keeps the anchor valid after capacity eviction or
// a geometry change: if the anchored row was removed, continue from the
// oldest retained line; with no history left, return to the live screen.
func (t *State) normalizeViewAnchorLocked() {
	if t.sbAnchor == 0 {
		return
	}
	for i := range t.sbHistory {
		if t.sbHistory[i].id == t.sbAnchor {
			return
		}
	}
	if len(t.sbHistory) == 0 {
		t.sbAnchor = 0
		return
	}
	t.sbAnchor = t.sbHistory[0].id
}
