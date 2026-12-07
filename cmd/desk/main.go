package main

import (
	"flag"
	"fmt"
	tb "github.com/nsf/termbox-go"
	"github.com/nsf/termbox-go/internal/desk"
	"os"
)

func main() {
	input := flag.String("fixture", "fixtures/roster.json", "roster input")
	once := flag.Bool("once", false, "draw one frame and exit")
	flag.Parse()
	r, err := desk.Load(*input)
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	if err = tb.Init(); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	defer tb.Close()
	selected := 0
	for {
		if err = desk.Draw(r, selected); err != nil {
			panic(err)
		}
		if *once {
			return
		}
		e := tb.PollEvent()
		if e.Type == tb.EventError {
			panic(e.Err)
		}
		if e.Type != tb.EventKey {
			continue
		}
		switch {
		case e.Ch == 'q' || e.Key == tb.KeyCtrlC:
			return
		case e.Key == tb.KeyArrowDown:
			selected = (selected + 1) % len(r.People)
		case e.Key == tb.KeyArrowUp:
			selected = (selected + len(r.People) - 1) % len(r.People)
		case e.Key == tb.KeyEnter:
			r.Advance(selected)
		}
	}
}
