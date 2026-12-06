package tview_test

import (
	"fmt"

	"github.com/gdamore/tcell/v2"
	"github.com/rivo/tview"
)

// ExampleViewport shows how a Viewport hosts a combined Grid/Flex settings
// panel made of InputFields, a Checkbox and Buttons. An inner Viewport scrolls
// the form while an outer Viewport wraps the whole Grid, demonstrating nested
// viewports and the content-coordinate contract: the form and its children
// keep layout coordinates rooted at (0,0), and the viewports translate and
// clip their drawing, cursor and mouse events.
//
// The example uses tcell's simulation screen so it can be exercised without a
// terminal; a real application would call app.Run() with a normal screen.
func ExampleViewport() {
	screen := tcell.NewSimulationScreen("UTF-8")
	if err := screen.Init(); err != nil {
		panic(err)
	}
	screen.SetSize(80, 24)

	app := tview.NewApplication().SetScreen(screen)

	// The settings form: the kind of panel the task describes.
	form := tview.NewForm().
		AddInputField("Host", "localhost", 20, nil, nil).
		AddInputField("Port", "8080", 10, nil, nil).
		AddInputField("Path", "/api/v1", 20, nil, nil).
		AddCheckbox("Use TLS", true, nil).
		AddButton("Save", func() {}).
		AddButton("Cancel", func() {})

	// Inner viewport: the form is laid out on a 28x30 content canvas while the
	// bordered frame only shows part of it.
	inner := tview.NewViewport(form)
	inner.SetBorder(true)
	inner.SetTitle("Connection")
	inner.SetContentSize(28, 30)

	// A fixed status panel sits beside the scrolling form inside a Grid.
	status := tview.NewTextView().SetText("Status\n\nready").SetBorder(true).SetTitle("Status")
	grid := tview.NewGrid().
		SetColumns(32, 0).
		SetRows(0)
	grid.AddItem(inner, 0, 0, 1, 1, 0, 0, false)
	grid.AddItem(status, 0, 1, 1, 1, 0, 0, false)

	// Outer viewport wraps the Grid; it can scroll the entire composition and
	// clips the inner viewport just like any other child subtree.
	outer := tview.NewViewport(grid)
	outer.SetBorder(true)
	outer.SetTitle("Settings")
	outer.SetContentSize(72, 24)
	outer.SetRect(0, 0, 80, 24)

	app.SetRoot(outer, false)
	app.SetFocus(form)
	app.ForceDraw()

	outerX, outerY := outer.GetOffset()
	innerX, innerY := inner.GetOffset()
	contentW, contentH := inner.GetContentSize()
	fmt.Printf("composition drawn: outer offset=(%d,%d), inner offset=(%d,%d), inner content=%dx%d\n",
		outerX, outerY, innerX, innerY, contentW, contentH)

	// Move the inner viewport programmatically and read the offset back; the
	// next draw would render the form at the new position.
	inner.SetOffset(0, 4)
	ix, iy := inner.GetOffset()
	fmt.Printf("inner scrolled to offset=(%d,%d)\n", ix, iy)
	// Output:
	// composition drawn: outer offset=(0,0), inner offset=(0,0), inner content=28x30
	// inner scrolled to offset=(0,4)
}
