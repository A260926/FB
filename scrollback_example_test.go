package vt10x_test

import (
	"bytes"
	"fmt"
	"strings"

	"github.com/hinshun/vt10x"
)

// ExampleScrollbackView shows a host wiring mouse-wheel events to the
// optional ScrollbackView and rendering the review window under the same
// Lock/Unlock convention as Cell/Cursor. Only the Go standard library and
// vt10x are used; the actual drawing calls are the host's own backend.
func ExampleScrollbackView() {
	var transcript bytes.Buffer
	term := vt10x.New(
		vt10x.WithWriter(&transcript),
		vt10x.WithSize(12, 3),
		vt10x.WithScrollback(16),
	)
	sv, ok := term.(vt10x.ScrollbackView)
	if !ok {
		panic("this vt10x build provides ScrollbackView")
	}

	// The child process output (here a fixed script) drives the live screen.
	term.Write([]byte("alpha\r\nbeta\r\ngamma\r\ndelta"))

	// A wheel notch up reports a positive delta: scroll toward older output.
	// Wheel down reports a negative delta and returns toward the live screen;
	// ScrollView clamps at both ends and is safe to call from an event loop
	// because it locks internally (like Terminal.Resize).
	onWheel := func(delta int) { sv.ScrollView(delta) }
	onWheel(1)

	// Render the visible window. Reads follow the existing lock convention:
	// lock once, read every ViewCell/ViewCursor, unlock.
	render := func() (string, bool) {
		term.Lock()
		defer term.Unlock()

		var screen strings.Builder
		for y := 0; y < 3; y++ {
			var line strings.Builder
			for x := 0; x < 12; x++ {
				line.WriteRune(sv.ViewCell(x, y).Char)
			}
			screen.WriteString(strings.TrimRight(line.String(), " "))
			screen.WriteByte('\n')
		}

		// The bool is the cursor visibility for the CURRENT view. While the
		// offset is positive it is false: the host must hide its text cursor
		// (and must not draw the live cursor at ViewCursor's coordinates,
		// which may be outside the review window). At offset 0 it matches
		// CursorVisible and the host draws the cursor at ViewCursor.
		_, cursorVisible := sv.ViewCursor()
		return strings.TrimRight(screen.String(), "\n"), cursorVisible
	}

	frame, cursorVisible := render()
	offset := func() int {
		term.Lock()
		defer term.Unlock()
		return sv.ViewOffset()
	}()
	history := func() int {
		term.Lock()
		defer term.Unlock()
		return sv.HistoryLen()
	}()

	fmt.Println(frame)
	fmt.Printf("cursorDrawn=%v offset=%d history=%d\n", cursorVisible, offset, history)

	// Wheel back down past the live position clamps to offset 0; the next
	// render follows new output again and the cursor is visible as usual.
	onWheel(-10)
	frame, cursorVisible = render()
	term.Lock()
	off := sv.ViewOffset()
	term.Unlock()
	fmt.Println(frame)
	fmt.Printf("cursorDrawn=%v offset=%d\n", cursorVisible, off)

	// Output:
	// alpha
	// beta
	// gamma
	// cursorDrawn=false offset=1 history=1
	// beta
	// gamma
	// delta
	// cursorDrawn=true offset=0
}
