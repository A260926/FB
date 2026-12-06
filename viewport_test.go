package tview

import (
	"fmt"
	"sync"
	"testing"

	"github.com/gdamore/tcell/v2"
	"github.com/rivo/tview/task_support/taskcheck"
)

// ---------------------------------------------------------------------------
// Test doubles
// ---------------------------------------------------------------------------

// stamp draws a single ASCII rune at the origin of its own rectangle. It is a
// minimal arbitrary Primitive used to verify coordinate translation.
type stamp struct {
	*Box
	ch rune
}

func newStamp(ch rune) *stamp {
	s := &stamp{ch: ch}
	s.Box = NewBox()
	s.Box.Primitive = s
	return s
}

func (s *stamp) Draw(screen tcell.Screen) {
	s.Box.DrawForSubclass(screen, s)
	x, y, _, _ := s.GetInnerRect()
	PrintSimple(screen, string(s.ch), x, y)
}

// fixedRune draws one rune at an explicit content coordinate, ignoring its own
// rectangle. Used for wide-character clipping checks.
type fixedRune struct {
	*Box
	ch rune
	fx int
	fy int
}

func newFixedRune(ch rune, x, y int) *fixedRune {
	f := &fixedRune{ch: ch, fx: x, fy: y}
	f.Box = NewBox()
	f.Box.Primitive = f
	return f
}

func (f *fixedRune) Draw(screen tcell.Screen) {
	screen.SetContent(f.fx, f.fy, f.ch, nil, tcell.StyleDefault)
}

// spyPoint records a mouse position received in content coordinates.
type spyPoint struct {
	x, y int
}

// clickSpy is a focusable primitive that records every MouseLeftDown it
// receives and consumes it.
type clickSpy struct {
	*Box
	mu     sync.Mutex
	points []spyPoint
}

func newClickSpy() *clickSpy {
	c := &clickSpy{}
	c.Box = NewBox()
	c.Box.Primitive = c
	c.SetBackgroundColor(tcell.ColorDarkCyan)
	return c
}

func (c *clickSpy) Draw(screen tcell.Screen) {
	c.Box.DrawForSubclass(screen, c)
	x, y, w, h := c.GetInnerRect()
	if w > 0 && h > 0 {
		PrintSimple(screen, "SPY", x, y)
	}
}

func (c *clickSpy) MouseHandler() func(action MouseAction, event *tcell.EventMouse, setFocus func(p Primitive)) (bool, Primitive) {
	return c.WrapMouseHandler(func(action MouseAction, event *tcell.EventMouse, setFocus func(p Primitive)) (bool, Primitive) {
		x, y := event.Position()
		if action == MouseLeftDown && c.InRect(x, y) {
			c.mu.Lock()
			c.points = append(c.points, spyPoint{x, y})
			c.mu.Unlock()
			setFocus(c)
			return true, nil
		}
		return false, nil
	})
}

func (c *clickSpy) Points() []spyPoint {
	c.mu.Lock()
	defer c.mu.Unlock()
	return append([]spyPoint(nil), c.points...)
}

// dragRecord is one mouse event delivered to dragThumb, in content coords.
type dragRecord struct {
	action MouseAction
	x, y   int
}

// dragThumb is a draggable control which starts an Application-level pointer
// capture on left down and keeps receiving move/up events until release.
type dragThumb struct {
	*Box
	mu       sync.Mutex
	dragging bool
	events   []dragRecord
	tx, ty   int
}

func newDragThumb() *dragThumb {
	d := &dragThumb{}
	d.Box = NewBox()
	d.Box.Primitive = d
	d.SetBackgroundColor(tcell.ColorDarkBlue)
	return d
}

func (d *dragThumb) Draw(screen tcell.Screen) {
	d.Box.DrawForSubclass(screen, d)
	x, y, w, _ := d.GetInnerRect()
	if w > 2 {
		PrintSimple(screen, "DRAG", x, y)
	}
}

func (d *dragThumb) MouseHandler() func(action MouseAction, event *tcell.EventMouse, setFocus func(p Primitive)) (bool, Primitive) {
	return d.WrapMouseHandler(func(action MouseAction, event *tcell.EventMouse, setFocus func(p Primitive)) (bool, Primitive) {
		x, y := event.Position()
		d.mu.Lock()
		d.events = append(d.events, dragRecord{action: action, x: x, y: y})
		switch action {
		case MouseLeftDown:
			if d.InRect(x, y) {
				d.dragging = true
				d.tx, d.ty = x, y
				d.mu.Unlock()
				setFocus(d)
				return true, d
			}
		case MouseMove:
			if d.dragging {
				d.tx, d.ty = x, y
				d.mu.Unlock()
				return true, d
			}
		case MouseLeftUp:
			if d.dragging {
				d.dragging = false
				d.tx, d.ty = x, y
				d.mu.Unlock()
				return true, nil
			}
		}
		d.mu.Unlock()
		return false, nil
	})
}

func (d *dragThumb) Dragging() bool {
	d.mu.Lock()
	defer d.mu.Unlock()
	return d.dragging
}

func (d *dragThumb) Records() []dragRecord {
	d.mu.Lock()
	defer d.mu.Unlock()
	return append([]dragRecord(nil), d.events...)
}

func (d *dragThumb) LastRecord() (dragRecord, bool) {
	d.mu.Lock()
	defer d.mu.Unlock()
	if len(d.events) == 0 {
		return dragRecord{}, false
	}
	return d.events[len(d.events)-1], true
}

// ---------------------------------------------------------------------------
// Shared test helpers
// ---------------------------------------------------------------------------

// newTestScreen creates an initialized simulation screen of the given size.
func newTestScreen(t *testing.T, w, h int) tcell.SimulationScreen {
	t.Helper()
	s := tcell.NewSimulationScreen("UTF-8")
	if err := s.Init(); err != nil {
		t.Fatalf("screen init: %v", err)
	}
	s.SetSize(w, h)
	return s
}

// newTestApp attaches an application to the screen. SetScreen re-initializes
// the simulation screen, so the requested size is re-applied afterwards.
func newTestApp(t *testing.T, s tcell.SimulationScreen, w, h int) *Application {
	t.Helper()
	app := NewApplication().SetScreen(s)
	s.SetSize(w, h)
	return app
}

// sendMouse drives the Application's production mouse dispatch path directly
// (the same fireMouseActions used by the Run event loop) and mirrors the
// bookkeeping the event loop performs after each EventMouse.
func sendMouse(app *Application, ev *tcell.EventMouse) (consumed, isDown bool) {
	consumed, isDown = app.fireMouseActions(ev)
	app.lastMouseButtons = ev.Buttons()
	if isDown {
		app.mouseDownX, app.mouseDownY = ev.Position()
	}
	return
}

func mouseAt(x, y int, buttons tcell.ButtonMask) *tcell.EventMouse {
	return tcell.NewEventMouse(x, y, buttons, tcell.ModNone)
}

// mapContentToScreen applies the forward Viewport transforms of vps in order,
// starting with the innermost viewport's content coordinate space.
func mapContentToScreen(vps []*Viewport, x, y int) (int, int) {
	for _, v := range vps {
		ix, iy, _, _ := v.GetInnerRect()
		ox, oy := v.GetOffset()
		x = x + ix - ox
		y = y + iy - oy
	}
	return x, y
}

func cellAt(s tcell.SimulationScreen, x, y int) (rune, int) {
	r, _, _, width := s.GetContent(x, y)
	return r, width
}

func pointEqual(p spyPoint, x, y int) bool { return p.x == x && p.y == y }

// minimalRevealOffset is the independent reference implementation of the
// spec's minimal-displacement reveal used to cross-check Viewport behavior.
func minimalRevealOffset(offX, offY, viewW, viewH, rx, ry, rw, rh int) (int, int) {
	ox, oy := offX, offY
	if rw >= viewW {
		ox = rx
	} else if rx < ox {
		ox = rx
	} else if rx+rw > ox+viewW {
		ox = rx + rw - viewW
	}
	if rh >= viewH {
		oy = ry
	} else if ry < oy {
		oy = ry
	} else if ry+rh > oy+viewH {
		oy = ry + rh - viewH
	}
	return ox, oy
}

// checkCell asserts the rune (and optionally width) at a screen cell.
func checkCell(c *taskcheck.C, s tcell.SimulationScreen, x, y int, want rune, wantWidth int, msg string) {
	r, w := cellAt(s, x, y)
	if wantWidth > 0 {
		c.Check(r == want && w == wantWidth, "%s: cell (%d,%d) = %q width=%d, want %q width=%d", msg, x, y, r, w, want, wantWidth)
	} else {
		c.Check(r == want, "%s: cell (%d,%d) = %q width=%d, want %q", msg, x, y, r, w, want)
	}
}

// ---------------------------------------------------------------------------
// Group 1: nested coordinates and wide-character clipping
// ---------------------------------------------------------------------------

func TestViewportCoordinates(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// --- API: content size, offset get/set and convergence ---
		s := newTestScreen(t, 80, 24)
		s.Clear()

		vp := NewViewport(NewBox())
		cw, ch := vp.GetContentSize()
		c.Check(cw == 0 && ch == 0, "new viewport content size should be 0,0, got %d,%d", cw, ch)

		vp.SetRect(0, 0, 20, 10)
		vp.SetContentSize(100, 80)
		cw, ch = vp.GetContentSize()
		c.Check(cw == 100 && ch == 80, "SetContentSize stores dimensions, got %d,%d", cw, ch)

		vp.SetOffset(50, 40)
		ox, oy := vp.GetOffset()
		c.Check(ox == 50 && oy == 40, "SetOffset/GetOffset round trip, got %d,%d", ox, oy)

		vp.SetOffset(999, 999)
		ox, oy = vp.GetOffset()
		c.Check(ox == 80 && oy == 70, "offset clamps to content-view max (80,70), got %d,%d", ox, oy)

		rx, ry, rw, rh := vp.GetRect()
		c.Check(rx == 0 && ry == 0 && rw == 20 && rh == 10,
			"Viewport.GetRect returns its own layout rect and is not rewritten by scrolling, got %d,%d %dx%d", rx, ry, rw, rh)

		// ScrollBy.
		c.Check(vp.ScrollBy(-5, -5), "ScrollBy reports movement")
		ox, oy = vp.GetOffset()
		c.Check(ox == 75 && oy == 65, "ScrollBy adjusts offset, got %d,%d", ox, oy)
		c.Check(vp.ScrollBy(1000, 1000), "ScrollBy clamp movement reported")
		ox, oy = vp.GetOffset()
		c.Check(ox == 80 && oy == 70, "ScrollBy clamps to max, got %d,%d", ox, oy)
		c.Check(!vp.ScrollBy(1, 1), "ScrollBy at boundary reports no movement")

		// Window grows -> offset converges.
		vp.SetRect(0, 0, 100, 80)
		ox, oy = vp.GetOffset()
		c.Check(ox == 0 && oy == 0, "offset converges when viewport grows, got %d,%d", ox, oy)

		// Content shrinks (and negative sizes are coerced) -> offset converges.
		vp2 := NewViewport(NewBox())
		vp2.SetRect(0, 0, 20, 10)
		vp2.SetContentSize(100, 80)
		vp2.SetOffset(80, 70)
		vp2.SetContentSize(-5, -7)
		cw, ch = vp2.GetContentSize()
		ox, oy = vp2.GetOffset()
		c.Check(cw == 0 && ch == 0 && ox == 0 && oy == 0,
			"negative content size coerced and offset converges, size=%d,%d offset=%d,%d", cw, ch, ox, oy)

		// --- Nested Viewports: content coords -> screen coords ---
		ns := newTestScreen(t, 80, 24)
		ns.Clear()

		mA := newStamp('A')
		mB := newStamp('B')
		innerLayout := NewFlex().SetDirection(FlexRow) // vertical stack: fixedSize = row height
		innerLayout.AddItem(mA, 1, 0, false)
		innerLayout.AddItem(mB, 1, 0, false)

		inner := NewViewport(innerLayout)
		inner.SetBorder(true)
		inner.SetContentSize(30, 16)

		outerLayout := NewFlex().SetDirection(FlexRow)
		outerLayout.AddItem(inner, 12, 0, false)

		outer := NewViewport(outerLayout)
		outer.SetBorder(true)
		outer.SetContentSize(50, 20)
		outer.SetRect(2, 1, 40, 15)
		outer.Draw(ns)

		// Outer border corner at its assigned screen rect.
		checkCell(c, ns, 2, 1, Borders.TopLeft, 0, "outer border top-left corner preserved")

		// Initial mapping (both offsets 0): A at screen (4,3), B at (4,4).
		checkCell(c, ns, 4, 3, 'A', 1, "nested content A maps to screen (4,3)")
		checkCell(c, ns, 4, 4, 'B', 1, "nested content B maps to screen (4,4)")

		// Child GetRect values remain in content coordinates.
		ax, ay, aw, ah := mA.GetRect()
		bx, by, bw, bh := mB.GetRect()
		c.Check(ax == 0 && ay == 0 && aw == 30 && ah == 1, "mA rect stays content-space (0,0,30,1), got %d,%d %dx%d", ax, ay, aw, ah)
		c.Check(bx == 0 && by == 1 && bw == 30 && bh == 1, "mB rect stays content-space (0,1,30,1), got %d,%d %dx%d", bx, by, bw, bh)
		ix, iy, iw, ih := inner.GetRect()
		c.Check(ix == 0 && iy == 0 && iw == 50 && ih == 12, "inner viewport rect is in outer content space (0,0,50,12), got %d,%d %dx%d", ix, iy, iw, ih)

		// Scroll the inner viewport by one row: A leaves the clip, B moves up.
		inner.SetOffset(0, 1)
		ns.Clear()
		outer.Draw(ns)
		checkCell(c, ns, 4, 3, 'B', 0, "after inner scroll B maps to (4,3)")
		leakedA := false
		for y := 2; y < 15; y++ {
			for x := 3; x < 41; x++ {
				if r, _ := cellAt(ns, x, y); r == 'A' {
					leakedA = true
				}
			}
		}
		c.Check(!leakedA, "scrolled-out A must not be painted inside outer clip")
		ax, ay, _, _ = mA.GetRect()
		c.Check(ax == 0 && ay == 0, "scrolling does not rewrite child GetRect, got %d,%d", ax, ay)

		// Scroll the outer layer too; the nested transform composes.
		outer.SetOffset(0, 1)
		ns.Clear()
		outer.Draw(ns)
		// B at inner content (0,1) with inner off (0,1) -> outer-content (1,1);
		// outer inner origin (3,2), outer off (0,1) -> screen (4,2).
		checkCell(c, ns, 4, 2, 'B', 0, "composed nested+outer scroll maps B to (4,2)")
		checkCell(c, ns, 2, 1, Borders.TopLeft, 0, "outer border corner survives scrolling")
		checkCell(c, ns, 41, 1, Borders.TopRight, 0, "outer top-right border at (41,1)")

		// --- Wide character clipping at the right edge + neighbor safety ---
		ws := newTestScreen(t, 40, 8)
		ws.Clear()
		neighbor := NewTextView().SetText("N")
		neighbor.SetRect(22, 5, 4, 1)
		neighbor.Draw(ws)

		wide := NewViewport(newFixedRune('界', 11, 0))
		wide.SetContentSize(30, 5)
		wide.SetRect(10, 5, 12, 3) // inner clip screen x[10,22), y[5,8)
		wide.Draw(ws)

		if r, w := cellAt(ws, 21, 5); r == '界' {
			c.Check(false, "wide rune straddling right clip edge must not paint its first cell, got %q width=%d", r, w)
		} else {
			c.Check(true, "wide rune straddling right clip edge dropped (cell (21,5) = %q width=%d)", r, w)
		}
		checkCell(c, ws, 22, 5, 'N', 1, "adjacent panel cell at (22,5) untouched by clipped wide rune")

		// Move the offset so both cells are inside.
		wide.SetOffset(1, 0)
		ws.Clear()
		neighbor.Draw(ws)
		wide.Draw(ws)
		checkCell(c, ws, 20, 5, '界', 2, "wide rune fully inside clip paints at (20,5) with width 2")
		checkCell(c, ws, 22, 5, 'N', 1, "adjacent panel still intact after wide char drawn fully visible")

		// Wide rune straddling the left edge of the clip is dropped as well.
		ls := newTestScreen(t, 40, 8)
		ls.Clear()
		leftWide := NewViewport(newFixedRune('界', 1, 0))
		leftWide.SetContentSize(30, 5)
		leftWide.SetRect(10, 5, 12, 3)
		leftWide.SetOffset(2, 0) // rune content x=1 maps to screen x=9 (cells 9,10)
		leftWide.Draw(ls)
		if r, _ := cellAt(ls, 10, 5); r == '界' {
			c.Check(false, "wide rune straddling left clip edge must leave (10,5) unwritten as wide glyph, got %q", r)
		} else {
			c.Check(true, "wide rune straddling left clip edge dropped (cell (10,5) = %q)", r)
		}

		// --- Empty content, nil content and zero-size viewports keep drawing ---
		es := newTestScreen(t, 20, 10)
		es.Clear()
		func() {
			defer func() {
				if rec := recover(); rec != nil {
					c.Check(false, "nil/empty/zero-size viewport draw panicked: %v", rec)
				}
			}()
			vNil := NewViewport(nil)
			vNil.SetRect(0, 0, 10, 5)
			vNil.Draw(es)

			vEmpty := NewViewport(NewFlex())
			vEmpty.SetRect(0, 0, 10, 5)
			vEmpty.Draw(es)

			vZero := NewViewport(newStamp('Z'))
			vZero.SetRect(3, 3, 0, 0)
			vZero.Draw(es)

			vZeroW := NewViewport(NewBox())
			vZeroW.SetRect(0, 0, 0, 5)
			vZeroW.Draw(es)

			// A normal draw on the same screen afterwards still works.
			ok := NewViewport(newStamp('O'))
			ok.SetContentSize(5, 1)
			ok.SetRect(0, 0, 5, 1)
			ok.Draw(es)
			if r, _ := cellAt(es, 0, 0); r != 'O' {
				c.Check(false, "normal viewport after zero-size draws should paint O at (0,0), got %q", r)
			} else {
				c.Check(true, "nil/empty/zero-size viewports draw without panic and subsequent draws work")
			}
		}()
	})
}

// ---------------------------------------------------------------------------
// Group 2: focus management and cursor reveal
// ---------------------------------------------------------------------------

type focusFixture struct {
	t      *testing.T
	app    *Application
	screen tcell.SimulationScreen
	outer  *Viewport
	inner  *Viewport
	form   *Form
	fields []*InputField
}

// newFocusFixture builds the nested settings form used by the focus tests:
//
//	screen 60x24
//	 outer Viewport (border) rect (0,0,60,24), content 40x60
//	  outer vertical Flex: header row (height 20), inner Viewport (height 12)
//	   inner Viewport (border) rect in outer content (0,20,40,12), content 36x30
//	    Form with n InputFields, item padding 0 -> field i at inner content (1,1+i)
func newFocusFixture(t *testing.T, n int) *focusFixture {
	t.Helper()
	s := newTestScreen(t, 60, 24)
	app := newTestApp(t, s, 60, 24)

	form := NewForm().SetItemPadding(0)
	fields := make([]*InputField, 0, n)
	for i := 0; i < n; i++ {
		f := NewInputField().SetLabel(fmt.Sprintf("F%02d", i)).SetFieldWidth(30)
		form.AddFormItem(f)
		fields = append(fields, f)
	}

	inner := NewViewport(form)
	inner.SetBorder(true)
	inner.SetContentSize(36, 30)

	header := NewTextView().SetText("HEADER")
	outerLayout := NewFlex().SetDirection(FlexRow) // vertical stack
	outerLayout.AddItem(header, 20, 0, false)
	outerLayout.AddItem(inner, 12, 0, false)

	outer := NewViewport(outerLayout)
	outer.SetBorder(true)
	outer.SetContentSize(40, 60)
	outer.SetRect(0, 0, 60, 24)

	app.SetRoot(outer, false)
	return &focusFixture{t: t, app: app, screen: s, outer: outer, inner: inner, form: form, fields: fields}
}

func (f *focusFixture) draw() {
	f.t.Helper()
	f.app.ForceDraw()
}

func (f *focusFixture) keyHandler() func(*tcell.EventKey, func(Primitive)) {
	return f.outer.InputHandler()
}

func (f *focusFixture) setFocus(p Primitive) {
	f.app.SetFocus(p)
}

// cursorInInnerContent returns the focused TextArea cursor position expressed
// in the inner Viewport's content coordinate space.
func (f *focusFixture) cursorInInnerContent() (int, int, *TextArea) {
	f.t.Helper()
	focused := f.app.GetFocus()
	ta, ok := focused.(*TextArea)
	if !ok {
		f.t.Fatalf("expected focused primitive to be *TextArea, got %T", focused)
	}
	trx, try, _, _ := ta.GetRect()
	cx := trx + ta.labelWidth + ta.cursor.actualColumn - ta.columnOffset
	cy := try + ta.cursor.row - ta.rowOffset
	return cx, cy, ta
}

// mappedCursor maps the inner-content cursor through inner then outer to the
// physical simulation screen coordinates.
func (f *focusFixture) mappedCursor() (int, int) {
	cx, cy, _ := f.cursorInInnerContent()
	return mapContentToScreen([]*Viewport{f.inner, f.outer}, cx, cy)
}

func TestViewportFocus(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// --- Tab through a nested form: minimal reveal at every layer ---
		fx := newFocusFixture(t, 10)
		fx.form.SetFocus(0)
		fx.draw() // establish layout rectangles with the container focused
		fx.app.SetFocus(fx.form)
		fx.draw()

		// Initial focus is field 0. The outer viewport must reveal the inner
		// viewport box (pushed below the fold by the 20-row header); the inner
		// viewport already shows field 0.
		ox, oy := fx.outer.GetOffset()
		ix, iy := fx.inner.GetOffset()
		c.Check(ox == 0 && oy == 10, "outer minimally reveals inner box on initial focus, offset=(0,10), got (%d,%d)", ox, oy)
		c.Check(ix == 0 && iy == 0, "inner does not scroll for fully visible field 0, offset=(0,0), got (%d,%d)", ix, iy)

		sx, sy, vis := fx.screen.GetCursor()
		ex, ey := fx.mappedCursor()
		c.Check(vis && sx == ex && sy == ey,
			"cursor for field 0 is translated and visible at mapped (%d,%d), simulation cursor=(%d,%d) vis=%v", ex, ey, sx, sy, vis)

		// Press Tab nine times to reach the last field. Each Tab goes through
		// the real root InputHandler chain (Viewport -> Flex -> Viewport -> Form).
		tab := tcell.NewEventKey(tcell.KeyTab, 0, tcell.ModNone)
		handler := fx.keyHandler()
		for i := 0; i < 9; i++ {
			handler(tab, fx.setFocus)
		}

		// Field 9 is at inner content y=10 with inner view height 10: the
		// minimal inner offset is 1 (window [1,11)). The outer offset stays 10
		// because the inner box is already fully revealed.
		ix, iy = fx.inner.GetOffset()
		ox, oy = fx.outer.GetOffset()
		c.Check(ix == 0 && iy == 1, "inner minimally reveals last field, offset=(0,1), got (%d,%d)", ix, iy)
		c.Check(ox == 0 && oy == 10, "outer keeps minimal offset when inner box already visible, got (%d,%d)", ox, oy)

		// The input caused the focus change; the very next draw must already
		// show the right content and cursor (no extra key press).
		fx.draw()
		sx, sy, vis = fx.screen.GetCursor()
		ex, ey = fx.mappedCursor()
		c.Check(vis && sx == ex && sy == ey && ex == 7 && ey == 21,
			"after Tab+draw cursor at mapped last-field (7,21), got simulation (%d,%d) vis=%v computed (%d,%d)", sx, sy, vis, ex, ey)

		// Label "F09" maps to screen cells (3,21)='F' and (5,21)='9'.
		checkCell(c, fx.screen, 3, 21, 'F', 0, "mapped label F")
		checkCell(c, fx.screen, 5, 21, '9', 0, "mapped label last char 9")

		// --- Immediate editing path through the viewport ---
		runeEvent := tcell.NewEventKey(tcell.KeyRune, 'X', tcell.ModNone)
		handler(runeEvent, fx.setFocus)
		fx.draw()
		c.Check(fx.fields[9].GetText() == "X", "keyboard input reaches the focused InputField through nested viewports, text=%q", fx.fields[9].GetText())
		checkCell(c, fx.screen, 7, 21, 'X', 0, "typed X painted at mapped input cell (7,21)")
		sx, sy, vis = fx.screen.GetCursor()
		ex, ey = fx.mappedCursor()
		c.Check(vis && sx == ex && sy == ey && ex == 8 && ey == 21,
			"cursor advances after typing and stays mapped at (8,21), got simulation (%d,%d) vis=%v computed (%d,%d)", sx, sy, vis, ex, ey)

		// --- Backtab to an already-visible field must not move layers ---
		backtab := tcell.NewEventKey(tcell.KeyBacktab, 0, tcell.ModNone)
		handler(backtab, fx.setFocus) // field 8 at inner y=9, inside window [1,11)
		ix, iy = fx.inner.GetOffset()
		c.Check(ix == 0 && iy == 1, "already visible field 8 does not move inner offset, got (%d,%d)", ix, iy)
		fx.draw()
		sx, sy, vis = fx.screen.GetCursor()
		ex, ey = fx.mappedCursor()
		c.Check(vis && sx == ex && sy == ey, "backtab cursor mapped at (%d,%d), got (%d,%d)", ex, ey, sx, sy)

		// --- External Application.SetFocus obeys the same reveal rule ---
		fx.inner.SetOffset(0, 0)
		fx.outer.SetOffset(0, 0)
		fx.app.SetFocus(fx.fields[2]) // field 2 at inner content (1,3)
		ix, iy = fx.inner.GetOffset()
		ox, oy = fx.outer.GetOffset()
		c.Check(ix == 0 && iy == 0, "external SetFocus: inner keeps offset for visible field 2, got (%d,%d)", ix, iy)
		c.Check(ox == 0 && oy == 10, "external SetFocus: outer re-reveals inner box minimally, got (%d,%d)", ox, oy)
		fx.draw()
		sx, sy, vis = fx.screen.GetCursor()
		ex, ey = fx.mappedCursor()
		c.Check(vis && sx == ex && sy == ey && ex == 7 && ey == 15,
			"external SetFocus cursor mapped at (7,15), got simulation (%d,%d) vis=%v computed (%d,%d)", sx, sy, vis, ex, ey)
		checkCell(c, fx.screen, 3, 15, 'F', 0, "external focus paints field 2 label F at mapped (3,15)")

		// --- Paste through the same dispatch/reveal path ---
		fx.outer.PasteHandler()("PASTE", fx.setFocus)
		fx.draw()
		c.Check(fx.fields[2].GetText() == "PASTE", "paste reaches focused InputField through viewports, text=%q", fx.fields[2].GetText())
		checkCell(c, fx.screen, 7, 15, 'P', 0, "pasted P painted at mapped input cell (7,15)")

		// --- Reference algorithm cross-check for minimal/oversize rules ---
		rv := NewViewport(NewBox())
		rv.SetRect(0, 0, 10, 10) // inner 10x10
		rv.SetContentSize(30, 30)
		rv.revealRect(2, 3, 20, 4) // wider than view -> X aligns start; Y already visible
		ox, oy = rv.GetOffset()
		c.Check(ox == 2 && oy == 0, "oversize width aligns start x=2 and visible y stays 0, got (%d,%d)", ox, oy)
		rv.revealRect(0, 12, 3, 2) // left of current x window and below y window
		ox, oy = rv.GetOffset()
		c.Check(ox == 0 && oy == 4, "minimal reveal moves x to 0 and y to 4, got (%d,%d)", ox, oy)
		// Fully visible rectangle leaves offset untouched.
		beforeX, beforeY := rv.GetOffset()
		rv.revealRect(2, 4, 3, 2) // inside window x[0,10), y[4,14) of offset (0,4) size 10
		ox, oy = rv.GetOffset()
		c.Check(ox == beforeX && oy == beforeY, "fully visible item does not move offset, got (%d,%d) from (%d,%d)", ox, oy, beforeX, beforeY)
		// The reference helper agrees with the implemented arithmetic.
		refX, refY := minimalRevealOffset(0, 0, 10, 10, 12, 12, 4, 4)
		c.Check(refX == 6 && refY == 6, "reference minimal reveal computes (6,6), got (%d,%d)", refX, refY)
	})
}

// ---------------------------------------------------------------------------
// Group 3: wheel cascade and drag capture
// ---------------------------------------------------------------------------

func TestViewportCapture(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// --- Wheel: inner first, boundary then outer; one action one layer ---
		ws := newTestScreen(t, 60, 20)
		wapp := newTestApp(t, ws, 60, 20)

		innerWheel := NewViewport(NewFlex())
		innerWheel.SetWheelStep(1)
		innerWheel.SetContentSize(40, 20) // max Y offset = 20-8 = 12
		// The inner box is placed by the outer vertical flex at height 8.
		wheelLayout := NewFlex().SetDirection(FlexRow)
		wheelLayout.AddItem(innerWheel, 8, 0, false)

		outerWheel := NewViewport(wheelLayout)
		outerWheel.SetWheelStep(1)
		outerWheel.SetContentSize(40, 30) // max Y offset = 30-10 = 20
		outerWheel.SetRect(0, 0, 40, 10)
		wapp.SetRoot(outerWheel, false)
		wapp.ForceDraw()

		wheelDown := func(y int) *tcell.EventMouse { return mouseAt(10, y, tcell.WheelDown) }

		// First notch moves only the inner layer.
		sendMouse(wapp, wheelDown(3))
		ix, iy := innerWheel.GetOffset()
		ox, oy := outerWheel.GetOffset()
		c.Check(ix == 0 && iy == 1 && ox == 0 && oy == 0,
			"first wheel notch scrolls inner only, inner=(0,%d) outer=(0,%d)", iy, oy)

		// Drive the inner to its boundary while asserting no action moves both.
		for notch := 2; notch <= 12; notch++ {
			beforeIY := innerWheel.offsetY
			beforeOY := outerWheel.offsetY
			sendMouse(wapp, wheelDown(3))
			_, iY := innerWheel.GetOffset()
			_, oY := outerWheel.GetOffset()
			dI, dO := iY-beforeIY, oY-beforeOY
			c.Check((dI == 1 && dO == 0) || (dI == 0 && dO == 1),
				"wheel notch %d moves exactly one layer (dI=%d dO=%d)", notch, dI, dO)
		}
		ix, iy = innerWheel.GetOffset()
		ox, oy = outerWheel.GetOffset()
		c.Check(iy == 12 && oy == 0, "inner reaches boundary (y=12) with outer still at 0, inner y=%d outer y=%d", iy, oy)

		// Next notch: inner is at its boundary -> outer scrolls instead.
		sendMouse(wapp, wheelDown(3))
		ix, iy = innerWheel.GetOffset()
		ox, oy = outerWheel.GetOffset()
		c.Check(iy == 12 && oy == 1, "boundary cascade scrolls outer only: inner y=%d outer y=%d", iy, oy)

		// Another notch keeps outer scrolling and inner pinned.
		sendMouse(wapp, wheelDown(3))
		_, iy = innerWheel.GetOffset()
		_, oy = outerWheel.GetOffset()
		c.Check(iy == 12 && oy == 2, "subsequent notch keeps outer scrolling, inner y=%d outer y=%d", iy, oy)

		// Wheel up is offered to the inner first again.
		sendMouse(wapp, mouseAt(10, 3, tcell.WheelUp))
		_, iy = innerWheel.GetOffset()
		_, oy = outerWheel.GetOffset()
		c.Check(iy == 11 && oy == 2, "wheel up scrolls inner back first, inner y=%d outer y=%d", iy, oy)

		// Wheel over an area outside the inner frame (inner box occupies
		// outer-content y[0,8); outer inner height is 10) scrolls outer directly.
		sendMouse(wapp, mouseAt(10, 9, tcell.WheelDown))
		_, iy = innerWheel.GetOffset()
		_, oy = outerWheel.GetOffset()
		c.Check(iy == 11 && oy == 3, "wheel outside inner frame scrolls outer directly, inner y=%d outer y=%d", iy, oy)

		// --- Drag capture through nested Viewports with live remapping ---
		ds := newTestScreen(t, 60, 20)
		dapp := newTestApp(t, ds, 60, 20)

		drag := newDragThumb()
		dragLayout := NewFlex().SetDirection(FlexRow)
		dragLayout.AddItem(drag, 3, 0, false)

		dragInner := NewViewport(dragLayout)
		dragInner.SetContentSize(40, 10)

		dragOuterLayout := NewFlex().SetDirection(FlexRow)
		dragOuterLayout.AddItem(dragInner, 12, 0, false)

		dragOuter := NewViewport(dragOuterLayout)
		dragOuter.SetContentSize(50, 30)
		dragOuter.SetRect(0, 0, 60, 20)
		dapp.SetRoot(dragOuter, false)
		dapp.ForceDraw()

		// Down on the drag control at screen (10,1) (mapping is identity then).
		sendMouse(dapp, mouseAt(10, 1, tcell.ButtonPrimary))
		c.Check(drag.Dragging(), "drag control enters dragging state on left down")
		c.Check(dapp.mouseCapturingPrimitive == Primitive(dragOuter),
			"Application pins the outermost Viewport as capture target, got %T", dapp.mouseCapturingPrimitive)
		rec, ok := drag.LastRecord()
		c.Check(ok && rec.action == MouseLeftDown && rec.x == 10 && rec.y == 1,
			"drag control received down in content coords (10,1), got %+v ok=%v", rec, ok)

		// Move with button held.
		sendMouse(dapp, mouseAt(12, 2, tcell.ButtonPrimary))
		rec, _ = drag.LastRecord()
		c.Check(rec.action == MouseMove && rec.x == 12 && rec.y == 2,
			"drag move delivered in current content coords (12,2), got %+v", rec)

		// Scroll the outer viewport mid-drag; the next move must use the new map.
		dragOuter.SetOffset(0, 4)
		sendMouse(dapp, mouseAt(14, 3, tcell.ButtonPrimary))
		rec, _ = drag.LastRecord()
		// screen (14,3) -> outer content y = 3 - 0 + 4 = 7 (inner chain identity).
		c.Check(rec.action == MouseMove && rec.x == 14 && rec.y == 7,
			"mid-drag scroll uses latest mapping: expected content (14,7), got (%d,%d)", rec.x, rec.y)

		// Move the outer window itself; mapping updates again.
		dragOuter.SetRect(5, 6, 50, 16) // inner origin (5,6); offset stays (0,4)
		sendMouse(dapp, mouseAt(20, 10, tcell.ButtonPrimary))
		rec, _ = drag.LastRecord()
		// forward screen = content + (5,6) - (0,4) = content + (5,2) -> content (15,8).
		c.Check(rec.action == MouseMove && rec.x == 15 && rec.y == 8,
			"mid-drag window move uses latest mapping: expected content (15,8), got (%d,%d)", rec.x, rec.y)

		// Pointer leaves the viewport entirely: events still reach the drag control.
		sendMouse(dapp, mouseAt(-30, -5, tcell.ButtonPrimary))
		rec, _ = drag.LastRecord()
		c.Check(rec.action == MouseMove && rec.x == -35 && rec.y == -7,
			"drag continues outside viewport with mapped coords (-35,-7), got (%d,%d)", rec.x, rec.y)
		c.Check(drag.Dragging() && dapp.mouseCapturingPrimitive == Primitive(dragOuter),
			"capture remains active while pointer is outside")

		// Release outside: the up reaches the control with the latest mapping and
		// capture ends.
		sendMouse(dapp, mouseAt(-30, -5, tcell.ButtonNone))
		rec, _ = drag.LastRecord()
		c.Check(rec.action == MouseLeftUp && rec.x == -35 && rec.y == -7,
			"release delivered to drag control in mapped coords (-35,-7), got (%+v)", rec)
		c.Check(!drag.Dragging(), "drag control reports released")
		c.Check(dapp.mouseCapturingPrimitive == nil, "Application capture released after up, got %T", dapp.mouseCapturingPrimitive)

		// A later hover inside the moved window is dispatched through normal
		// hit-testing again and must not resurrect the drag.
		before := len(drag.Records())
		sendMouse(dapp, mouseAt(20, 11, tcell.ButtonNone))
		c.Check(!drag.Dragging() && dapp.mouseCapturingPrimitive == nil, "no capture after release")
		rec, _ = drag.LastRecord()
		c.Check(len(drag.Records()) > before && rec.action == MouseMove && rec.x == 15 && rec.y == 9,
			"post-release move via normal chain maps to (15,9), last=%+v countDelta=%d", rec, len(drag.Records())-before)

		// --- Ordinary clicks cannot hit clipped content ---
		cs := newTestScreen(t, 60, 20)
		capp := newTestApp(t, cs, 60, 20)

		hit := newClickSpy()
		spy := newClickSpy()
		clickLayout := NewFlex().SetDirection(FlexRow)
		for i := 0; i < 12; i++ {
			clickLayout.AddItem(nil, 1, 0, false) // spacer rows 0..11
		}
		clickLayout.AddItem(hit, 1, 0, false) // row 12 -> content rect (0,12,30,1)
		for i := 0; i < 7; i++ {
			clickLayout.AddItem(nil, 1, 0, false) // spacer rows 13..19
		}
		clickLayout.AddItem(spy, 1, 0, false) // row 20 -> clipped when offset y=10, view h=5

		clickVP := NewViewport(clickLayout)
		clickVP.SetContentSize(30, 25)
		clickVP.SetRect(0, 0, 30, 5)
		clickVP.SetOffset(0, 10)
		capp.SetRoot(clickVP, false)
		capp.ForceDraw()

		// Click at screen (2,2) -> content (2,12): hits the visible row-12 spy.
		sendMouse(capp, mouseAt(2, 2, tcell.ButtonPrimary))
		hitPoints := hit.Points()
		c.Check(len(hitPoints) == 1 && pointEqual(hitPoints[0], 2, 12),
			"visible child receives click in content coords (2,12), got %+v", hitPoints)
		c.Check(len(spy.Points()) == 0, "clipped row-20 spy must not receive the in-frame click, got %+v", spy.Points())

		// Click at y=10, outside the 5-row viewport (the clipped spy's
		// un-scrolled screen position) hits nothing inside.
		sendMouse(capp, mouseAt(2, 10, tcell.ButtonPrimary))
		c.Check(len(spy.Points()) == 0, "click outside viewport frame cannot hit clipped spy, got %+v", spy.Points())
		c.Check(len(hit.Points()) == 1, "outside-frame click does not reach visible spy either, got %+v", hit.Points())

		// --- Preserve the normal InputField editing path inside a Viewport ---
		es := newTestScreen(t, 40, 10)
		eapp := newTestApp(t, es, 40, 10)
		field := NewInputField()
		evp := NewViewport(field)
		evp.SetContentSize(20, 1)
		evp.SetRect(0, 0, 20, 1)
		eapp.SetRoot(evp, false)
		eapp.SetFocus(field)
		eapp.ForceDraw()
		evp.InputHandler()(tcell.NewEventKey(tcell.KeyRune, 'Z', tcell.ModNone), func(p Primitive) { eapp.SetFocus(p) })
		eapp.ForceDraw()
		c.Check(field.GetText() == "Z", "InputField editing path preserved inside Viewport, text=%q", field.GetText())
		checkCell(c, es, 0, 0, 'Z', 0, "edited rune rendered through viewport at (0,0)")

		// --- Existing Button activation (down + synthesized click) through a Viewport ---
		bs := newTestScreen(t, 30, 5)
		bapp := newTestApp(t, bs, 30, 5)
		activations := 0
		btn := NewButton("OK").SetSelectedFunc(func() { activations++ })
		bvp := NewViewport(btn)
		bvp.SetContentSize(10, 1)
		bvp.SetRect(0, 0, 10, 1)
		bapp.SetRoot(bvp, false)
		bapp.ForceDraw()
		sendMouse(bapp, mouseAt(2, 0, tcell.ButtonPrimary)) // down (also emits a hover move)
		sendMouse(bapp, mouseAt(2, 0, tcell.ButtonNone))    // up -> Application synthesizes Click
		c.Check(activations == 1, "Button inside Viewport activates once via mouse click, activations=%d", activations)
		c.Check(bapp.GetFocus() == Primitive(btn), "Button receives focus through Viewport dispatch, focus=%T", bapp.GetFocus())
	})
}
