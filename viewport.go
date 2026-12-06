package tview

import (
	"github.com/gdamore/tcell/v2"
	"github.com/mattn/go-runewidth"
)

// defaultViewportWheelStep is the number of content cells scrolled per wheel
// notch when the wheel event is not handled by the hosted subtree.
const defaultViewportWheelStep = 3

// Viewport is a scrollable container which hosts an arbitrary [Primitive]
// subtree (for example a [Flex]/[Grid] composition of [InputField]s,
// [Button]s and custom draggable controls).
//
// The hosted subtree is laid out in content coordinates with its origin at
// (0, 0): Viewport calls the content root's SetRect with the size configured
// via [Viewport.SetContentSize] and never rewrites the rectangles reported by
// the subtree's primitives. Viewport itself keeps the rectangle assigned by
// its parent layout; the translation between content coordinates and actual
// screen cells is performed internally while drawing and while forwarding
// mouse and cursor events.
//
// Drawing is clipped to the viewport's inner rectangle (inside its border and
// padding): child primitives can never write into the border, into adjacent
// panels or outside an outer viewport's clip. Wide runes are only drawn when
// both of their cells lie inside the visible area, so no half character is
// left at an edge.
//
// Two-dimensional scrolling is controlled with [Viewport.SetOffset] and
// [Viewport.GetOffset]. Offsets are clamped to the legal range whenever the
// content size, the viewport size or the offset itself changes; empty content
// and zero-sized viewports remain drawable.
//
// Viewport participates in the normal focus management of [Application]:
// keyboard, paste and mouse events are forwarded to the focused subtree, and
// whenever focus moves to a descendant, every enclosing Viewport scrolls by
// the minimum amount required to reveal it. A focused item that is already
// fully visible is not moved; an item larger than the viewport is aligned to
// its start edge.
//
// Mouse events are translated into the content coordinate space before being
// passed down. Wheel events are offered to the inner subtree first; only when
// an inner Viewport has reached its boundary (and reports the event as
// unconsumed) does an outer Viewport scroll, so a single wheel action never
// moves two layers.
//
// Pointer captures started by a descendant drag control are multiplexed by the
// Viewport: while a drag is active, subsequent move and release events are
// routed to the captured control with the latest coordinate mapping, even if
// the pointer leaves the viewport or the viewport is scrolled or moved in the
// meantime.
//
// Viewports may be nested arbitrarily. The existing [Primitive] interface and
// all ordinary non-scrolling layouts continue to work unchanged.
type Viewport struct {
	*Box

	// content is the hosted primitive subtree, laid out in content coords.
	content Primitive

	// The size of the content coordinate canvas.
	contentWidth  int
	contentHeight int

	// The top-left corner of the visible window in content coordinates.
	offsetX int
	offsetY int

	// Cells scrolled per wheel notch.
	wheelStep int

	// captured is the primitive in the hosted subtree which currently owns
	// a pointer capture (a drag). It may itself be a nested Viewport. While
	// non-nil, events are routed directly to it instead of hit-testing.
	captured Primitive
}

// NewViewport returns a new Viewport hosting content. The content may be nil
// (an empty viewport).
func NewViewport(content Primitive) *Viewport {
	v := &Viewport{
		content:   content,
		wheelStep: defaultViewportWheelStep,
	}
	v.Box = NewBox()
	v.Box.Primitive = v
	return v
}

// SetContent replaces the hosted subtree. Any active pointer capture is
// dropped.
func (v *Viewport) SetContent(content Primitive) *Viewport {
	v.content = content
	v.captured = nil
	return v
}

// GetContent returns the hosted primitive subtree, or nil if the viewport is
// empty.
func (v *Viewport) GetContent() Primitive {
	return v.content
}

// SetContentSize sets the width and height of the content coordinate canvas
// in which the hosted subtree is laid out. The values are clamped to zero or
// positive. The scroll offset is converged into the legal range immediately.
func (v *Viewport) SetContentSize(width, height int) *Viewport {
	if width < 0 {
		width = 0
	}
	if height < 0 {
		height = 0
	}
	v.contentWidth = width
	v.contentHeight = height
	v.clampOffset()
	return v
}

// GetContentSize returns the configured content width and height.
func (v *Viewport) GetContentSize() (width, height int) {
	return v.contentWidth, v.contentHeight
}

// SetOffset sets the scroll offset, i.e. the content coordinate shown at the
// top-left corner of the viewport's inner rectangle. The value is clamped to
// [0, contentWidth-innerWidth] and [0, contentHeight-innerHeight].
func (v *Viewport) SetOffset(x, y int) *Viewport {
	v.offsetX = x
	v.offsetY = y
	v.clampOffset()
	return v
}

// GetOffset returns the current (clamped) scroll offset in content
// coordinates.
func (v *Viewport) GetOffset() (x, y int) {
	return v.offsetX, v.offsetY
}

// ScrollBy moves the offset by the given number of cells on each axis and
// clamps the result to the legal range. It reports whether the offset
// actually changed.
func (v *Viewport) ScrollBy(dx, dy int) bool {
	beforeX, beforeY := v.offsetX, v.offsetY
	v.offsetX += dx
	v.offsetY += dy
	v.clampOffset()
	return v.offsetX != beforeX || v.offsetY != beforeY
}

// SetWheelStep sets the number of content cells scrolled per wheel notch when
// the hosted subtree does not handle the wheel event itself. A non-positive
// value is ignored.
func (v *Viewport) SetWheelStep(step int) *Viewport {
	if step > 0 {
		v.wheelStep = step
	}
	return v
}

// SetRect sets the viewport's position and size in its parent's coordinate
// space. The scroll offset is converged to the new legal range.
func (v *Viewport) SetRect(x, y, width, height int) {
	v.Box.SetRect(x, y, width, height)
	v.clampOffset()
}

// clampOffset restricts the offset to the range allowed by the content size
// and the current inner rectangle size.
func (v *Viewport) clampOffset() {
	_, _, viewWidth, viewHeight := v.GetInnerRect()
	maxX := v.contentWidth - viewWidth
	if maxX < 0 {
		maxX = 0
	}
	maxY := v.contentHeight - viewHeight
	if maxY < 0 {
		maxY = 0
	}
	if v.offsetX < 0 {
		v.offsetX = 0
	} else if v.offsetX > maxX {
		v.offsetX = maxX
	}
	if v.offsetY < 0 {
		v.offsetY = 0
	} else if v.offsetY > maxY {
		v.offsetY = maxY
	}
}

// Draw draws the viewport frame and then the hosted subtree through a
// coordinate-translating, clipping screen wrapper.
func (v *Viewport) Draw(screen tcell.Screen) {
	v.Box.DrawForSubclass(screen, v)
	v.clampOffset()

	innerX, innerY, innerWidth, innerHeight := v.GetInnerRect()
	if innerWidth <= 0 || innerHeight <= 0 || v.content == nil {
		return
	}

	// Reveal the focused descendant using the rectangles from the previous
	// layout pass; the subsequent draw uses the resulting offset.
	v.revealFocused()

	// The subtree always lays out in content coordinates rooted at (0, 0).
	v.content.SetRect(0, 0, v.contentWidth, v.contentHeight)

	clipped := &viewportScreen{
		Screen:   screen,
		originX:  innerX,
		originY:  innerY,
		clipX:    innerX,
		clipY:    innerY,
		clipW:    innerWidth,
		clipH:    innerHeight,
		contentW: v.contentWidth,
		contentH: v.contentHeight,
		offsetX:  v.offsetX,
		offsetY:  v.offsetY,
	}
	v.content.Draw(clipped)
}

// Focus is called when the viewport itself receives focus. Focus is delegated
// to the hosted subtree so that forms and layouts can pick their focused item.
func (v *Viewport) Focus(delegate func(p Primitive)) {
	if v.content != nil {
		v.content.Focus(delegate)
	}
	v.Box.Focus(delegate)
}

// focusChain implements [Primitive].
func (v *Viewport) focusChain(chain *[]Primitive) bool {
	if v.content != nil && v.content.focusChain(chain) {
		if chain != nil {
			*chain = append(*chain, v)
		}
		return true
	}
	return v.Box.focusChain(chain)
}

// focused is called after the focus chain changed; it reveals the newly focused
// descendant with minimal scrolling.
func (v *Viewport) focused() {
	v.Box.focused()
	v.revealFocused()
}

// InputHandler forwards key events to the focused part of the subtree.
func (v *Viewport) InputHandler() func(event *tcell.EventKey, setFocus func(p Primitive)) {
	return v.WrapInputHandler(func(event *tcell.EventKey, setFocus func(p Primitive)) {
		if v.content == nil {
			return
		}
		if handler := v.content.InputHandler(); handler != nil {
			handler(event, setFocus)
		}
	})
}

// PasteHandler forwards paste events to the focused part of the subtree.
func (v *Viewport) PasteHandler() func(text string, setFocus func(p Primitive)) {
	return v.WrapPasteHandler(func(text string, setFocus func(p Primitive)) {
		if v.content == nil {
			return
		}
		if handler := v.content.PasteHandler(); handler != nil {
			handler(text, setFocus)
		}
	})
}

// MouseHandler returns the mouse handler which translates coordinates, clips
// hit-testing to the inner frame, cascades wheel events and multiplexes drag
// captures.
func (v *Viewport) MouseHandler() func(action MouseAction, event *tcell.EventMouse, setFocus func(p Primitive)) (consumed bool, capture Primitive) {
	return v.WrapMouseHandler(v.handleMouse)
}

// handleMouse is the viewport's default mouse implementation.
func (v *Viewport) handleMouse(action MouseAction, event *tcell.EventMouse, setFocus func(p Primitive)) (consumed bool, capture Primitive) {
	// An active drag capture is routed to the captured target with the
	// current mapping, independent of the pointer position.
	if v.captured != nil {
		return v.routeCaptured(action, event, setFocus)
	}

	x, y := event.Position()
	innerX, innerY, innerWidth, innerHeight := v.GetInnerRect()
	inside := x >= innerX && x < innerX+innerWidth &&
		y >= innerY && y < innerY+innerHeight

	if isViewportWheelAction(action) {
		if !inside {
			// The pointer is outside this frame; an ancestor viewport (or
			// another container) handles the wheel event.
			return false, nil
		}

		// Give the inner subtree (including nested viewports) first chance.
		consumed, capture = v.dispatchContent(action, event, setFocus)
		if consumed {
			if capture != nil {
				v.captured = capture
				return true, v
			}
			return true, nil
		}

		// Nothing inside consumed the wheel: scroll this viewport. A changed
		// offset means the action was handled; at the boundary ScrollBy
		// returns false and the event propagates to an outer viewport.
		if v.scrollWheel(action) {
			return true, nil
		}
		return false, nil
	}

	if !inside {
		// Clicks on the border or the box area focus the viewport; clicks
		// completely outside the rectangle are not handled here.
		if action == MouseLeftDown && v.InRect(x, y) {
			setFocus(v)
			return true, nil
		}
		return false, nil
	}

	consumed, capture = v.dispatchContent(action, event, setFocus)
	if consumed {
		if capture != nil {
			// The Application pins this Viewport as the capturing primitive;
			// routeCaptured forwards events to the actual descendant target.
			v.captured = capture
			return true, v
		}
		return true, nil
	}

	// A press on empty inner area focuses the viewport (and, via Focus, the
	// subtree's default focused item).
	if action == MouseLeftDown {
		setFocus(v)
		return true, nil
	}
	return false, nil
}

// routeCaptured forwards an event belonging to an active drag capture to the
// captured descendant using the latest coordinate mapping.
func (v *Viewport) routeCaptured(action MouseAction, event *tcell.EventMouse, setFocus func(p Primitive)) (consumed bool, capture Primitive) {
	target := v.captured
	handler := target.MouseHandler()
	if handler == nil {
		v.captured = nil
		return false, nil
	}

	consumed, captured := handler(action, v.translateEvent(event), setFocus)
	if captured == nil {
		// The captured control released the drag.
		v.captured = nil
		return consumed, nil
	}

	if captured != target {
		v.captured = captured
	}
	// Keep the Application-level capture pinned to this viewport.
	return consumed, v
}

// dispatchContent forwards an event with coordinates translated from the
// viewport's parent coordinate space into its content coordinate space.
func (v *Viewport) dispatchContent(action MouseAction, event *tcell.EventMouse, setFocus func(p Primitive)) (bool, Primitive) {
	if v.content == nil {
		return false, nil
	}
	handler := v.content.MouseHandler()
	if handler == nil {
		return false, nil
	}
	return handler(action, v.translateEvent(event), setFocus)
}

// translateEvent returns a copy of event whose position is expressed in the
// viewport's content coordinates.
func (v *Viewport) translateEvent(event *tcell.EventMouse) *tcell.EventMouse {
	x, y := event.Position()
	innerX, innerY, _, _ := v.GetInnerRect()
	return tcell.NewEventMouse(
		x-innerX+v.offsetX,
		y-innerY+v.offsetY,
		event.Buttons(),
		event.Modifiers(),
	)
}

// scrollWheel applies the configured wheel step for a wheel action.
func (v *Viewport) scrollWheel(action MouseAction) bool {
	switch action {
	case MouseScrollUp:
		return v.ScrollBy(0, -v.wheelStep)
	case MouseScrollDown:
		return v.ScrollBy(0, v.wheelStep)
	case MouseScrollLeft:
		return v.ScrollBy(-v.wheelStep, 0)
	case MouseScrollRight:
		return v.ScrollBy(v.wheelStep, 0)
	default:
		return false
	}
}

// revealFocused scrolls the minimum amount needed to make the focused
// descendant visible. In a nested setup, each Viewport reveals the outermost
// nested Viewport found in the focus chain (whose rectangle is expressed in
// this viewport's content space); if there is no nested Viewport boundary,
// the bottom-most focused primitive is used.
func (v *Viewport) revealFocused() {
	if v.content == nil {
		return
	}

	var chain []Primitive
	if !v.content.focusChain(&chain) || len(chain) == 0 {
		return
	}

	var target Primitive
	for _, primitive := range chain {
		if nested, ok := primitive.(*Viewport); ok {
			target = nested // Keep the outermost nested viewport in the chain.
		}
	}
	if target == nil {
		target = chain[0]
	}

	// Focus resting on the content root itself (e.g. a container which took
	// focus without delegating to an item) has no specific item to reveal;
	// scrolling for its rectangle could otherwise overwrite an explicitly
	// configured offset before the first layout pass.
	if target == v.content {
		return
	}

	x, y, width, height := target.GetRect()
	v.revealRect(x, y, width, height)
}

// revealRect adjusts the offset minimally so that the given content-space
// rectangle is inside the visible window.
func (v *Viewport) revealRect(x, y, width, height int) {
	if width <= 0 || height <= 0 {
		return
	}
	_, _, viewWidth, viewHeight := v.GetInnerRect()
	offsetX, offsetY := v.offsetX, v.offsetY

	switch {
	case width >= viewWidth:
		// An item at least as wide as the viewport aligns its start edge.
		offsetX = x
	case x < offsetX:
		offsetX = x
	case x+width > offsetX+viewWidth:
		offsetX = x + width - viewWidth
	}

	switch {
	case height >= viewHeight:
		offsetY = y
	case y < offsetY:
		offsetY = y
	case y+height > offsetY+viewHeight:
		offsetY = y + height - viewHeight
	}

	v.offsetX, v.offsetY = offsetX, offsetY
	v.clampOffset()
}

// isViewportWheelAction reports whether action is a wheel action.
func isViewportWheelAction(action MouseAction) bool {
	switch action {
	case MouseScrollUp, MouseScrollDown, MouseScrollLeft, MouseScrollRight:
		return true
	default:
		return false
	}
}

// viewportScreen wraps a tcell.Screen so that all coordinate-bearing calls
// made by the hosted subtree are translated from content coordinates to the
// wrapped screen's coordinate space and clipped to the viewport's inner
// rectangle. All other Screen methods are delegated unchanged.
type viewportScreen struct {
	tcell.Screen

	// originX/originY is the inner rectangle origin in the wrapped screen's
	// coordinate space.
	originX, originY int

	// The clip rectangle in the wrapped screen's coordinate space.
	clipX, clipY, clipW, clipH int

	// The content canvas size reported by Size().
	contentW, contentH int

	// The scroll offset in content coordinates.
	offsetX, offsetY int
}

// forward maps content coordinates to the wrapped screen's coordinates.
func (s *viewportScreen) forward(x, y int) (int, int) {
	return x + s.originX - s.offsetX, y + s.originY - s.offsetY
}

// SetContent translates and clips a cell write. Wide runes are forwarded only
// when both occupied cells are inside the clip rectangle.
func (s *viewportScreen) SetContent(x, y int, primary rune, combining []rune, style tcell.Style) {
	screenX, screenY := s.forward(x, y)
	if screenY < s.clipY || screenY >= s.clipY+s.clipH {
		return
	}

	if runewidth.RuneWidth(primary) >= 2 {
		// Both cells of a wide character must be in the final visible area.
		if screenX < s.clipX || screenX+1 >= s.clipX+s.clipW {
			return
		}
	} else if screenX < s.clipX || screenX >= s.clipX+s.clipW {
		return
	}

	s.Screen.SetContent(screenX, screenY, primary, combining, style)
}

// ShowCursor translates and clips the cursor position. A cursor outside the
// visible area hides the underlying cursor.
func (s *viewportScreen) ShowCursor(x, y int) {
	screenX, screenY := s.forward(x, y)
	if screenX < s.clipX || screenX >= s.clipX+s.clipW ||
		screenY < s.clipY || screenY >= s.clipY+s.clipH {
		s.Screen.HideCursor()
		return
	}
	s.Screen.ShowCursor(screenX, screenY)
}

// GetContent translates a read back into content coordinates.
func (s *viewportScreen) GetContent(x, y int) (primary rune, combining []rune, style tcell.Style, width int) {
	return s.Screen.GetContent(x+s.originX-s.offsetX, y+s.originY-s.offsetY)
}

// Size reports the content canvas size so that text clipping performed by
// widgets uses content coordinates rather than the physical screen size.
func (s *viewportScreen) Size() (width, height int) {
	return s.contentW, s.contentH
}
