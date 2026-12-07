// Command grapheme replays a terminal frame that draws the two-column
// 👩‍💻 grapheme cluster through the production termbox grapheme API and
// asserts the observed cell/query state. It is driven by tools/run.mjs in a
// real PTY.
package main

import (
	"fmt"
	"os"

	tb "github.com/nsf/termbox-go"
)

const technologist = "\U0001F469‍\U0001F4BB" // 👩‍💻
const acute = "é"                            // e + combining acute accent

func fail(format string, args ...any) {
	fmt.Fprintf(os.Stderr, "grapheme example: "+format+"\n", args...)
	os.Exit(1)
}

func main() {
	if err := tb.Init(); err != nil {
		fail("Init: %v", err)
	}

	if err := tb.SetGrapheme(0, 0, technologist, tb.ColorWhite, tb.ColorDefault); err != nil {
		tb.Close()
		fail("SetGrapheme: %v", err)
	}
	if err := tb.Flush(); err != nil {
		tb.Close()
		fail("Flush: %v", err)
	}

	text, width := tb.GetGrapheme(0, 0)
	if text != technologist || width != 2 {
		tb.Close()
		fail("GetGrapheme head = %q/%d, want %q/2", text, width, technologist)
	}
	tailText, tailWidth := tb.GetGrapheme(1, 0)
	if tailText != "" || tailWidth != 0 {
		tb.Close()
		fail("GetGrapheme tail = %q/%d, want \"\"/0", tailText, tailWidth)
	}

	head := tb.GetCell(0, 0)
	if head.Ch != '\U0001F469' || head.Fg != tb.ColorWhite || head.Bg != tb.ColorDefault {
		tb.Close()
		fail("head Cell = %+v, want first rune with supplied attributes", head)
	}
	tail := tb.GetCell(1, 0)
	if tail.Ch != 0 || tail.Fg != tb.ColorWhite || tail.Bg != tb.ColorDefault {
		tb.Close()
		fail("tail Cell = %+v, want {Ch:0, Fg:white, Bg:default}", tail)
	}

	// A combining-mark cluster next to the wide one exercises the same path.
	if err := tb.SetGrapheme(3, 0, acute, tb.ColorCyan, tb.ColorDefault); err != nil {
		tb.Close()
		fail("SetGrapheme combining: %v", err)
	}
	if err := tb.Flush(); err != nil {
		tb.Close()
		fail("second Flush: %v", err)
	}
	if s, w := tb.GetGrapheme(3, 0); s != acute || w != 1 {
		tb.Close()
		fail("combining cluster = %q/%d, want %q/1", s, w, acute)
	}

	tb.Close()
	fmt.Println("GRAPHEME_EXAMPLE_OK")
}
