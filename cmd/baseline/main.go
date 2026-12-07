package main

import (
	"fmt"
	tb "github.com/nsf/termbox-go"
	"github.com/nsf/termbox-go/internal/desk"
)

func main() {
	r, err := desk.Load("fixtures/roster.json")
	if err != nil {
		panic(err)
	}
	if err = tb.Init(); err != nil {
		panic(err)
	}
	checks := 0
	check := func(ok bool) {
		if !ok {
			panic("baseline assertion failed")
		}
		checks++
	}
	check(len(r.People) == 3)
	check(desk.Draw(r, 0) == nil)
	check(tb.GetCell(2, 2).Ch == 'A' && tb.GetCell(20, 2).Ch == 'r')
	check(tb.GetCell(2, 4).Ch == '陈')
	r.Advance(0)
	check(r.People[0].Status == "busy")
	check(desk.Draw(r, 0) == nil && tb.GetCell(20, 2).Ch == 'b')
	tb.SetCell(40, 2, 'Z', tb.ColorWhite, tb.ColorDefault)
	check(tb.Flush() == nil && tb.GetCell(40, 2).Ch == 'Z')
	tb.Close()
	fmt.Printf("BASELINE_OK people=3 assertions=%d state=busy\n", checks)
}
