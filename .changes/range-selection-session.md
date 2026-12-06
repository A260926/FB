---
type: feature
---
Add an opt-in `rangeSelection="session"` mode. A Shift-hold becomes one live
range preview: the first Shift+Arrow snapshots the selection, anchor, and focus;
each further arrow recomputes the range from the anchor against the tree's
current identities (safe across `data` replacement, reorder, deletion, and
folder collapse/re-expand); Shift-release commits, and Escape or focus leaving
the tree restores the snapshot. Disabled rows are never added, pre-existing
selections outside the range survive, and `onSelect` reports the full surviving
selection once per change. The default behavior is unchanged, and no session is
created when `disableMultiSelection` is set.
