package desk

import (
	"github.com/clipperhouse/uax29/v2/graphemes"
	"github.com/mattn/go-runewidth"
	tb "github.com/nsf/termbox-go"
)

// labelWidth is the fixed width policy required for grapheme labels
// (see GRAPHEME_API.md): no EastAsianWidth locale bias, strict emoji
// neutral handling.
var labelWidth = runewidth.Condition{EastAsianWidth: false, StrictEmojiNeutral: true}

// label paints one label row by iterating complete extended grapheme clusters
// and updating each cluster (plus its one or two columns) through the
// grapheme-aware entry point. The fixed column budget is enforced per whole
// cluster: a cluster that cannot fit is omitted entirely, never truncated.
// Other panels may still draw with the legacy rune-cell entries.
func label(x, y, budget int, text string, fg tb.Attribute) {
	cx := x
	used := 0
	it := graphemes.FromString(text)
	for it.Next() {
		cluster := it.Value()
		w := labelWidth.StringWidth(cluster)
		if w != 1 && w != 2 {
			// The termbox entry rejects such input; skip it as a whole.
			continue
		}
		if used+w > budget {
			// Not enough room for the complete cluster; omit it and keep
			// trying later (narrower) clusters within the remaining budget.
			continue
		}
		if err := tb.SetGrapheme(cx, y, cluster, fg, tb.ColorDefault); err != nil {
			// Coordinate/validation failure against the live buffer: stop
			// rather than painting a partial label.
			return
		}
		cx += w
		used += w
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
