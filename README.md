# Blessed independent width policies

Each `Screen` can carry its own table of per-code-point column-width
overrides, so two screens in one process can disagree about how many columns
a character occupies without changing any text, tag or style.

Use Node 22+; no npm installation is required.

- Existing behavior: `node task_support/run.cjs baseline`
- Terminal demonstration: `node task_support/demo.cjs`
  (`Ctrl-W` toggles the width table, `Ctrl-R` cycles the terminal width,
  `Ctrl-Q` exits; the active policy is shown in the header)
- Feature tests: `node task_support/run.cjs target`
- `task_support/screen.cjs` creates real Screen/Program/Textarea instances on
  Node streams and sends keyboard and resize events through Program.

## Per-screen width overrides

Configure a screen through the constructor or at runtime:

```js
const screen = blessed.screen({ fullUnicode: true, widthOverrides: {
  '·': 2, 'Ω': 2, '😀': 2, '中': 1
}});

screen.setWidthOverrides({ '·': 1 });   // returns the Screen
screen.getWidthOverrides();              // returns a detached copy
screen.charWidth('😀');                   // width of the first code point
screen.strWidth('{bold}A·{/bold}');       // width of ordinary text, tags stripped
```

Scope and rules:

- A table only replaces the width of the code points it lists. Unlisted
  characters keep the upstream Blessed rules, and combining marks stay
  zero-width (they remain attached to the preceding base cell).
- Keys must be exactly one Unicode scalar value whose upstream width is
  non-zero and printable. Control characters, lone surrogate halves,
  combining marks and multi-character keys are rejected; values must be the
  numbers `1` or `2`. Every problem is a `TypeError`, the whole table is
  validated first, and a failed call leaves the current table, layout and
  cursor untouched.
- The table must be a plain object (not `null`, an array or a `Map`).
  `getWidthOverrides()` and the `widthchange` event return copies; mutating
  them, or mutating the object originally passed in, never changes the
  screen. An empty table restores the default widths.
- Non-empty tables require a screen created with `fullUnicode`; screens
  without that mode keep their existing behavior and only accept an empty
  table.
- A successful change emits exactly one `widthchange` event (with a copy of
  the new table); setting an identical table emits nothing. On the next
  render every wrapping, alignment, shrink, visible-cell and end-cursor
  cache is rebuilt even if the text and window size did not change. Wide
  cells that no longer fit at the right border wrap onto the next line
  instead of overwriting the border or leaving a half character.
- The policy flows through every widget: `Element.strWidth`, wrapping,
  left/right/center alignment, shrink widths, Screen drawing and
  screenshots, and the Textarea end cursor, soft wrapping and scrolling.
  Text editing stays end-of-input only.
- Policies are per screen. Two screens may render alternately with
  different tables without affecting each other, and the independent
  `blessed.unicode.charWidth` / `blessed.unicode.strWidth` helpers always
  measure against the default upstream table.
