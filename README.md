# vt10x

[![Build Status](https://travis-ci.org/hinshun/vt10x.svg?branch=master)](https://travis-ci.org/hinshun/vt10x)
[![GoDoc](https://godoc.org/github.com/hinshun/vt10x?status.svg)](https://godoc.org/github.com/hinshun/vt10x)

Package vt10x is a vt10x terminal emulation backend, influenced
largely by st, rxvt, xterm, and iTerm as reference. Use it for terminal
muxing, a terminal emulation frontend, or wherever else you need
terminal emulation.

## Scrollback

`New(vt10x.WithScrollback(n))` retains up to `n` physical lines that leave
the **main** screen through a full-height upward scroll: a bottom line feed
(`LF`/`CRLF`), automatic wrap at the last column, `IND` (`ESC D`), `NEL`
(`ESC E`) and a full-height `SU` (`CSI S`). A non-positive `n` (the default
when the option is absent) disables history. Once `n` lines are retained the
oldest are discarded.

Rows inside a `DECSTBM` scroll region, `DL` (`CSI M`, even with the cursor on
the first row), downward scroll (`SD`/`RI`/`IL`), rows trimmed by `Resize`
and all output on the alternate screen are never added to history. Retained
rows are independent deep copies of the characters, colors and styles as they
left the screen, so the live screen reusing the same line storage cannot
mutate history; history colors go through the same palette override
(`colorOverride`, e.g. `OSC 4`/`OSC 10`) mapping as `Cell`.

The optional view is a separate interface; the existing `Terminal` and `View`
interfaces are unchanged:

```go
term := vt10x.New(vt10x.WithWriter(tty), vt10x.WithSize(cols, rows), vt10x.WithScrollback(10000))
sv, ok := term.(vt10x.ScrollbackView) // ok is always true for the built-in terminal
```

`ScrollbackView` provides `HistoryLen`, `ScrollView`, `ViewOffset`,
`ViewCell` and `ViewCursor`. Offset `0` is the live screen; positive offsets
scroll toward older output. The review window is anchored to the original top
row the user jumped to, not to a fixed distance from the live screen: new
output while reviewing keeps that row on top, and if capacity evicts it the
window continues from the oldest retained row with the offset clamped.
`CSI 3 J` on the main screen clears history and returns to the live screen
without clearing the live grid; `CSI 2 J` keeps its usual clear-screen
behavior; `CSI 3 J` on the alternate screen does not touch main history.
Column resizes never reflow history rows (narrow clips, wide pads default
spaces and widening reveals the old suffix); row resizes keep the anchored
top row and clamp only when the window no longer fits. Switching to the
alternate screen shows only the alt screen (`ViewOffset()==0`, `ScrollView`
is a no-op) while the main review position is preserved and restored on
switch-back.

`Cell`, `Cursor`, `String` and the terminal's replies to process queries
(`CSI 6 n` CPR, `CSI 5 n` DSR, OSC color queries) always describe the live
screen and are unaffected by browsing.

### Wiring a mouse wheel and the review cursor

`ScrollView` locks the state itself (like `Resize`); the read methods follow
the existing `Lock`/`Unlock` convention, exactly like `Cell`/`Cursor`. A
host built only on the Go standard library (plus its own drawing backend, no
GUI framework) can feed wheel events straight through and render under one
lock:

```go
// wheelDelta is the platform wheel delta: positive means wheel up (older
// output), negative means wheel down (newer output). ScrollView clamps the
// result to [0, HistoryLen()].
func onWheel(sv vt10x.ScrollbackView, wheelDelta int) {
    sv.ScrollView(wheelDelta)
}

func renderFrame(term vt10x.Terminal, sv vt10x.ScrollbackView, cols, rows int) {
    term.Lock()
    defer term.Unlock()

    for y := 0; y < rows; y++ {
        for x := 0; x < cols; x++ {
            g := sv.ViewCell(x, y) // review window; == Cell at offset 0
            drawGlyph(x, y, g)
        }
    }

    cursor, visible := sv.ViewCursor()
    if !visible {
        // offset > 0 (reviewing): hide the text cursor entirely. The live
        // cursor keeps running underneath and may be outside the viewport.
        hideCursor()
    } else if term.CursorVisible() {
        // offset == 0: draw the normal block/bar cursor at cursor.X/Y.
        drawCursor(cursor.X, cursor.Y)
    }
}
```

When the wheel scrolls back to offset `0` (or the process emits
`CSI 3 J`), `ViewCursor` reports the live cursor again and the host resumes
drawing it; new output is followed automatically. A runnable, standard-library
example is `ExampleScrollbackView` in `scrollback_example_test.go`, and the
contract regression suite lives in `scrollback_target_test.go`
(`TestScrollbackContract`).
