package desk

import (
	"github.com/mattn/go-runewidth"
	tb "github.com/nsf/termbox-go"
)

// label paints into an existing row. Other panels may still use rune cells.
func label(x, y, budget int, text string, fg tb.Attribute) {
	for _, r := range text {
		w := runewidth.RuneWidth(r)
		if w < 1 {
			w = 1
		}
		if budget < w {
			return
		}
		tb.SetCell(x, y, r, fg, tb.ColorDefault)
		x += w
		budget -= w
	}
}
func Draw(r Roster, selected int) error {
	if err := tb.Clear(tb.ColorDefault, tb.ColorDefault); err != nil {
		return err
	}
	label(2, 0, 36, r.Title, tb.ColorCyan)
	for i, p := range r.People {
		fg := tb.ColorWhite
		if i == selected {
			fg = tb.ColorYellow
		}
		label(2, i+2, 16, p.Name, fg)
		label(20, i+2, 12, p.Status, tb.ColorGreen)
	}
	label(2, len(r.People)+4, 50, "Up/Down select | Enter toggle | q quit", tb.ColorCyan)
	return tb.Flush()
}
