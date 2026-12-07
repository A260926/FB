# Grapheme cells for the operations desk

The requested public API is `SetGrapheme(x, y int, text string, fg, bg Attribute) error` and `GetGrapheme(x, y int) (text string, width int)` in package termbox. Add the implementation in `grapheme.go` and integrate the existing code. Preserve the layout of `Cell`; external clients use positional literals and mutate `CellBuffer()`.

A valid `text` is valid UTF-8 containing exactly one extended grapheme cluster under the vendored uax29/v2 rules. Reject all C0, DEL and C1 controls. Compute width with `runewidth.Condition{EastAsianWidth: false, StrictEmojiNeutral: true}.StringWidth(text)`; only 1 and 2 are accepted. Empty, combining-only and multiple-cluster inputs are errors. Invalid coordinates and width-2 writes in the last column are errors. Every rejected write leaves all cells and cluster metadata unchanged. No Unicode normalization is required.

The head cell exposes its first rune and supplied attributes through `GetCell`. A width-2 cluster owns the following cell; its visible `Cell` is `{Ch: 0, Fg: fg, Bg: bg}`, and `GetGrapheme` on that tail returns `"", 0`. On heads the getter returns the complete original text and width. On ordinary legacy cells it returns the rune string with the existing renderer's rune-width policy (zero/control cells return `"", 0`; space returns `" ", 1`), outside the buffer it returns `"", 0`.

New writes and explicit legacy `SetCell`/`SetChar` calls dissolve every existing grapheme span they touch, including when a legacy setter supplies the same head rune. Unwritten cells of dissolved spans become spaces and retain their own existing attributes. Then the requested write takes effect. A new wide span can replace two distinct old spans. `SetFg`/`SetBg` applied to either occupied cell changes that attribute on the entire span without discarding text. Out-of-bounds legacy operations retain their old no-op behavior.

Direct `CellBuffer` edits cannot call a setter. A span whose exposed head or tail Cell differs from its last synchronized state is dissolved before the next setter, `GetGrapheme` or `Flush`: edited Cells are kept exactly as written, unedited members become spaces with retained attributes. Assigning an identical Cell is indistinguishable from no edit and has no effect. Direct edits outside a span remain ordinary legacy writes. Calling `GetCell` alone does not have to reconcile direct edits. Do not change `CellBuffer` into a copy.

`Clear`, `Sync`, `Close`/`Init` and resize must not leave stale ownership. Clear removes all spans. Resize preserves complete spans in the surviving rectangle, and removes an entire span if its tail falls beyond the new right edge; surviving cells of such a span become spaces. Growing later does not resurrect it. Sync repaints the current complete spans without losing text.

`Flush` must output every cluster as its original UTF-8 bytes, move the cursor by its occupied columns and compare full text, width and attributes with the previous frame. A change from `é` to `è` must not be suppressed just because the first rune and colors match. Replacing a wide span must erase its obsolete footprint. With a hidden cursor, a second unchanged Flush emits zero bytes. Preserve ordinary legacy rune rendering and attributes.

The app's `internal/desk/view.go` labels should iterate complete clusters and call the new API. Keep the fixed label budgets; omit a cluster that cannot completely fit rather than outputting a partial cluster. Retain the keyboard selection/toggle/quit loop and legacy plugin drawing.

The target is POSIX terminals (Linux/macOS). Native Windows console grapheme rendering is outside this change; its old API must remain compilable.
